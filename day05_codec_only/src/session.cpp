#include "session.hpp"
#include "logger.hpp"
#include "iso8583_parser.hpp"
#include <stdexcept>
#include <string>
#include <algorithm>
#include <unistd.h>
#include <ctime>
#include <cstdlib>
#include <cstdint>
#include <memory>
#include <chrono>
#include <boost/asio.hpp>

#include "policy_types.hpp"

namespace payment_gateway {
namespace {
std::string now_utc() {
    const auto t = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer),
                  "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

int get_timeout(const char* name, int default_value)
{
    if (const char* value = std::getenv(name))
    {
        try
        {
            std::string str(value);
            std::size_t pos = 0;

            const int parsed = std::stoi(str, &pos);

            if (pos == str.size() && parsed > 0)
                return parsed;
        }
        catch (const std::exception&)
        {
            // Keep default value
        }
    }

    return default_value;
}
std::string transaction_date(const std::string& mmdd) {
    if(mmdd.size()!=4 || mmdd.find_first_not_of("0123456789")!=std::string::npos)
        throw DatabaseError("invalid transaction date");
    const int mm=std::stoi(mmdd.substr(0,2)),dd=std::stoi(mmdd.substr(2,2));
    if(mm<1||mm>12||dd<1||dd>31)throw DatabaseError("invalid transaction date");
    std::time_t current=std::time(nullptr);
    std::tm now{};gmtime_r(&current,&now);
    std::tm candidate=now;
    candidate.tm_mon=mm-1;candidate.tm_mday=dd;
    candidate.tm_hour=12;candidate.tm_min=0;candidate.tm_sec=0;
    candidate.tm_isdst=0;
    std::time_t timestamp=timegm(&candidate);
    if(timestamp>current+15552000) candidate.tm_year-=1;
    else if(timestamp<current-15552000)candidate.tm_year+=1;
    candidate.tm_hour=12;
    timestamp=timegm(&candidate);
    std::tm checked{};gmtime_r(&timestamp,&checked);
    if(checked.tm_mon!=mm-1||checked.tm_mday!=dd)throw DatabaseError("invalid transaction date");
    char result[11];std::strftime(result,sizeof(result),"%Y-%m-%d",&checked);
    return result;
}
std::string right_trim(std::string v) {
    while(!v.empty() && v.back()==' ')v.pop_back();
    return v;
}
}
void Session::record_transaction(const ParsedMessage& msg, const char* direction) {
    if(!database_)return;
    static constexpr struct {const char* req;const char* response;const char* op;} types[]={
        {"0100","0110","AUTHORIZATION"},
        {"0200","0210","FINANCIAL"},
        {"0220","0230","ADVICE"},
        {"0420","0430","REVERSAL"}
    };
    const bool is_request=std::string(direction)=="request";
    const char* operation=nullptr;
    for(const auto& type:types){
        if(msg.mti==(is_request?type.req:type.response)) {operation=type.op;break;}
    }
    if(!operation)return;
    if(!msg.present[11]||!msg.present[37]||!msg.present[13])return;
    const std::string& stan=msg.fields[11];
    const std::string& rrn=msg.fields[37];
    const std::string day=transaction_date(msg.fields[13]);
    auto tx=database_->begin_transaction();
    if(is_request){
        auto existing=database_->prepare(
            "SELECT id FROM transactions WHERE stan=:stan AND rrn=:rrn "
            "AND transaction_date=:day AND operation=:operation LIMIT 1");
        existing.bind(":stan",std::string_view(stan));
        existing.bind(":rrn",std::string_view(rrn));
        existing.bind(":day",std::string_view(day));
        existing.bind(":operation",std::string_view(operation));
        if(existing.step()) {tx.commit();return;}
        if(!msg.present[4])return;
        const auto amount=static_cast<std::int64_t>(std::stoll(msg.fields[4]));
        auto insert=database_->prepare(
            "INSERT INTO transactions(stan,rrn,transaction_date,cardholder_ref,merchant_ref,"
            "operation,amount_minor,currency,status,outcome_code,created_at,completed_at) "
            "VALUES(:stan,:rrn,:day,NULL,:merchant,:op,:amount,:currency,'PENDING',NULL,:created,NULL)");
        insert.bind(":stan",std::string_view(stan));
        insert.bind(":rrn",std::string_view(rrn));
        insert.bind(":day",std::string_view(day));
        insert.bind(":merchant",std::string_view(msg.present[42]?right_trim(msg.fields[42]):""));
        insert.bind(":op",std::string_view(operation));
        insert.bind(":amount",amount);
        insert.bind(":currency",std::string_view(msg.present[49]?msg.fields[49]:""));
        const std::string received=now_utc();
        insert.bind(":created",std::string_view(received));
        (void)insert.step();
    } else {
        if(!msg.present[39])return;
        auto update=database_->prepare(
            "UPDATE transactions SET status=:status, outcome_code=:code,completed_at=:completed "
            "WHERE id=(SELECT id FROM transactions WHERE stan=:stan AND rrn=:rrn "
            "AND transaction_date=:day AND operation=:operation ORDER BY id DESC LIMIT 1) "
            "AND status='PENDING'");
        const std::string status=msg.fields[39]=="00"?"APPROVED":"DECLINED";
        update.bind(":status",std::string_view(status));
        update.bind(":code",std::string_view(msg.fields[39]));
        const std::string completed=now_utc();
        update.bind(":completed",std::string_view(completed));
        update.bind(":stan",std::string_view(stan));
        update.bind(":rrn",std::string_view(rrn));
        update.bind(":day",std::string_view(day));
        update.bind(":operation",std::string_view(operation));
        (void)update.step();
    }
    tx.commit();
}

void Session::observe_frames(std::string& pending, const char* data,
                             std::size_t size, const char* direction)
{
    if (size) pending.append(data, size);
    const bool request = std::string(direction) == "request";
    if (stopped_ || (request && request_in_progress_)) return;
    if (pending.size() < 2) return;
    const std::size_t length =
        (static_cast<std::size_t>(static_cast<unsigned char>(pending[0])) << 8U)
        | static_cast<unsigned char>(pending[1]);
    if (!length) { log("Invalid frame length"); stop(); return; }
    if (pending.size() - 2 < length) return;
    if (request) { request_start_ = Clock::now(); request_in_progress_ = true; }
    auto frame = std::make_shared<std::string>(pending.substr(0, length + 2));
    pending.erase(0, length + 2);
    try {
        const auto message = Iso8583Parser{}.parse(frame->substr(2));
        try { record_transaction(message, direction); }
        catch (const std::exception&) { log("Database persistence failed"); }
        log(std::string(direction) + " ISO8583 MTI=" + message.mti);
        if (request) {
            process_request(message, frame);
        } else {
            if (!request_in_progress_ || !pending.empty()) {
                log("Unexpected upstream response"); stop(); return;
            }
            authorizer_timer_.cancel();
            const std::string rc = message.present[39] ? message.fields[39] : "absent";
            auto self = shared_from_this();
            asio::async_write(client_, asio::buffer(*frame),
                [self, frame, rc](const boost::system::error_code& error, std::size_t) {
                    if (error) { self->stop(); return; }
                    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-self->request_start_).count();
                    log("Upstream response RC=" + rc + " latency_ms=" + std::to_string(elapsed));
                    self->finish_request();
                });
        }
    } catch (const ParseError&) { log("Invalid ISO8583 message"); stop(); }
      catch (const std::exception&) { log("Message processing failed"); stop(); }
}

Session::Session(asio::io_context& io, tcp::endpoint destination)
    : client_(io),
      authorizer_(io),
      destination_(destination),
      authorizer_timer_(io)
{
    connection_timeout_ms_ =
        get_timeout("ISO8583_CONNECTION_TIMEOUT_MS", 3000);

    response_timeout_ms_ =
        get_timeout("ISO8583_RESPONSE_TIMEOUT_MS", 5000);

    const char* path = std::getenv("ISO8583_DB_PATH");

    if (path && *path)
    {
        try
        {
            database_ = std::make_unique<Database>(path);
        }
        catch (const std::exception& error)
        {
            log(std::string("Database unavailable: ") + error.what());
        }
    }
}
tcp::socket& Session::client(){return client_;}


void Session::start() { read_client(); }

void Session::read_client()
{
    if (stopped_ || request_in_progress_) return;
    observe_frames(pending_requests_, nullptr, 0, "request");
    if (stopped_ || request_in_progress_) return;
    auto self = shared_from_this();
    client_.async_read_some(asio::buffer(to_authorizer_),
        [self](const boost::system::error_code& error, std::size_t bytes) {
            if (self->stopped_) return;
            if (error) {
                if (!self->pending_requests_.empty()) log("Client disconnected with incomplete frame");
                self->stop(); return;
            }
            self->observe_frames(self->pending_requests_, self->to_authorizer_.data(), bytes, "request");
            if (!self->stopped_ && !self->request_in_progress_) self->read_client();
        });
}

void Session::finish_request()
{
    request_in_progress_ = false;
    read_client();
}

void Session::connect_authorizer(std::shared_ptr<std::string> buffer)
{
    auto self = shared_from_this();
    authorizer_timer_.expires_after(std::chrono::milliseconds(connection_timeout_ms_));
    authorizer_timer_.async_wait([self](const boost::system::error_code& error) {
        if (!error && !self->stopped_) { log("Authorizer connection timeout"); self->stop(); }
    });
    authorizer_.async_connect(destination_, [self, buffer](const boost::system::error_code& error) {
        if (self->stopped_) return;
        self->authorizer_timer_.cancel();
        if (error) { log("Authorizer connection failed"); self->stop(); return; }
        self->authorizer_connected_ = true;
        self->send_to_authorizer(buffer);
    });
}

void Session::send_to_authorizer(std::shared_ptr<std::string> buffer)
{
    auto self = shared_from_this();
    authorizer_timer_.expires_after(std::chrono::milliseconds(response_timeout_ms_));
    authorizer_timer_.async_wait([self](const boost::system::error_code& error) {
        if (!error && !self->stopped_) { log("Authorizer response timeout"); self->stop(); }
    });
    asio::async_write(authorizer_, asio::buffer(*buffer),
        [self, buffer](const boost::system::error_code& error, std::size_t) {
            if (self->stopped_) return;
            if (error) { self->stop(); return; }
            self->read_authorizer();
        });
}

void Session::read_authorizer()
{
    auto self = shared_from_this();
    authorizer_.async_read_some(asio::buffer(to_client_),
        [self](const boost::system::error_code& error, std::size_t bytes) {
            if (self->stopped_) return;
            if (error) { log("Authorizer disconnected or read failed"); self->stop(); return; }
            self->observe_frames(self->pending_responses_, self->to_client_.data(), bytes, "response");
            if (!self->stopped_ && !self->pending_responses_.empty()) self->read_authorizer();
        });
}

void Session::stop()
{
    if (stopped_)
        return;

    stopped_ = true;

    boost::system::error_code ignored;

    authorizer_timer_.cancel(ignored);

    client_.close(ignored);
    authorizer_.close(ignored);
}
void serve_client(tcp::socket::native_handle_type fd,tcp::endpoint destination){
    try {
        asio::io_context io;
        auto session=std::make_shared<Session>(io,destination);
        boost::system::error_code error;
        session->client().assign(tcp::v4(),fd,error);
        if(error){::close(fd);throw std::runtime_error("Socket assignment: "+error.message());}
        session->start();io.run();
    }catch(const std::exception& error){log(std::string("Session failure: ")+error.what());}
}


void Session::process_request(const ParsedMessage& message, std::shared_ptr<std::string> frame)
{
    pt::Decision result = decisions::allowed;
    if (message.mti == "0100" || message.mti == "0200")
        result = policy.policies_check(message, database_);
    if (result.result == pt::PolicyResult::Allow)
        forward_to_authorizer(frame);
    else
        send_decline_client(message, result);
}

void Session::forward_to_authorizer(std::shared_ptr<std::string> buffer)
{
    if (authorizer_connected_) send_to_authorizer(buffer);
    else connect_authorizer(buffer);
}

void Session::send_decline_client(const ParsedMessage& message,const pt::Decision& decision)
{
    ParsedMessage response{message};
    response.mti[2]++;
    // Add response code
    response.present[39] = true;
    response.fields[39] = decision.response;

    // Compose response
    Iso8583Parser parser{};
    const std::string payload = parser.compose(response);

    const auto length = payload.size();

    if (length == 0 || length > 65535)
    {
        stop();
        return;
    }

    // Add TCP header
    auto buffer = std::make_shared<std::string>();

    buffer->push_back(static_cast<char>((length >> 8) & 0xFF));
    buffer->push_back(static_cast<char>(length & 0xFF));
    buffer->append(payload);

    // Update database
    try
    {
        record_transaction(response, "response");
    }
    catch (const std::exception&)
    {
        log("Database persistence failed");
    }

    // Send response to client
    auto self = shared_from_this();

    asio::async_write(
        client_,
        asio::buffer(*buffer),
        [self, buffer](const boost::system::error_code& error,std::size_t)
        {
            if (error) { self->stop(); return; }
            if (!self->stopped_) self->finish_request();
        }
    );
    const auto elapsed =std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-request_start_).count();
    log("Local response RC=" + decision.response + " latency_ms=" + std::to_string(elapsed));
}

}
