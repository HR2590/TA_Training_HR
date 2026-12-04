#include "session.hpp"
#include "logger.hpp"
#include "iso8583_parser.hpp"
#include <stdexcept>
#include <string>
#include <algorithm>
#include <unistd.h>

namespace payment_gateway {
void Session::observe_frames(std::string& pending,const char* data,std::size_t size,const char* direction) {
    constexpr std::size_t header_size=2;
    constexpr std::size_t max_frame_size=65535;
    pending.append(data,size);
    static const Iso8583Parser parser{};
    while(pending.size()>=header_size) {
        const auto b0=static_cast<unsigned char>(pending[0]);
        const auto b1=static_cast<unsigned char>(pending[1]);
        const std::size_t length=(static_cast<std::size_t>(b0)<<8U)|b1;
        if(length==0 || length>max_frame_size){log(std::string(direction)+" invalid frame length");pending.clear();return;}
        if(pending.size()-header_size<length)return;
        const std::string payload=pending.substr(header_size,length);
        try {
            const auto message=parser.parse(payload);
            // DAY 4 TODO: persist request/response business data here.
            // Read ISO8583_DB_PATH (same file across workers), own a per-worker
            // Database, and correlate by STAN + RRN + transaction_date.
            // Never block forwarding on SQLite failure or log sensitive fields.
                        // Identify financial operation
            std::string operation;
            bool is_request = false;

            if (message.mti == "0100" || message.mti == "0110") {
                operation = "AUTHORIZATION";
                is_request = message.mti == "0100";
            }
            else if (message.mti == "0200" || message.mti == "0210") {
                operation = "FINANCIAL";
                is_request = message.mti == "0200";
            }
            else if (message.mti == "0220" || message.mti == "0230") {
                operation = "ADVICE";
                is_request = message.mti == "0220";
            }
            else if (message.mti == "0420" || message.mti == "0430") {
                operation = "REVERSAL";
                is_request = message.mti == "0420";
            }

            // Transaction persistence
            if (database_ && !operation.empty()) {

                try {
                    if (!message.present[11] ||
                        !message.present[37] ||
                        !message.present[13]) {
                        throw DatabaseError("Missing correlation fields");
                    }

                    const auto& stan = message.fields[11];
                    const auto& rrn  = message.fields[37];
                    const auto& day  = message.fields[13];

                    // UTC date and timestamp
                    const std::time_t now = std::time(nullptr);
                    std::tm utc{};

                    if (!gmtime_r(&now, &utc))
                        throw DatabaseError("UTC conversion failed");

                    int year = utc.tm_year + 1900;

                    const std::string month = day.substr(0, 2);
                    const std::string month_day = day.substr(2, 2);

                    if (utc.tm_mon == 0 && month == "12")
                        --year;
                    else if (utc.tm_mon == 11 && month == "01")
                        ++year;

                    const std::string transaction_date =
                        std::to_string(year) + "-" +
                        month + "-" + month_day;

                    char timestamp[32]{};

                    if (!std::strftime(timestamp, sizeof(timestamp),
                                       "%Y-%m-%dT%H:%M:%SZ", &utc))
                        throw DatabaseError("Timestamp failed");

                    auto transaction = database_->begin_transaction();

                    // INSERT request
                    if (is_request) {

                        auto stmt = database_->prepare(R"SQL(
                            INSERT INTO transactions (
                                stan, rrn, transaction_date,
                                operation, amount_minor,
                                merchant_ref, currency, created_at
                            )
                            SELECT
                                :stan, :rrn, :day,
                                :operation, :amount,
                                RTRIM(:merchant), :currency, :timestamp
                            WHERE NOT EXISTS (
                                SELECT 1 FROM transactions
                                WHERE stan = :stan
                                  AND rrn = :rrn
                                  AND transaction_date = :day
                                  AND operation = :operation
                                  AND amount_minor IS :amount
                                  AND merchant_ref IS RTRIM(:merchant)
                                  AND currency IS :currency
                            )
                        )SQL");

                        stmt.bind(":stan", stan);
                        stmt.bind(":rrn", rrn);
                        stmt.bind(":day", transaction_date);
                        stmt.bind(":operation", operation);

                        constexpr int kAmount = 5;
                        constexpr int kMerchant = 6;
                        constexpr int kCurrency = 7;

                        if (message.present[4]) {
                            stmt.bind(":amount",
                                static_cast<std::int64_t>(
                                    std::stoll(message.fields[4])));
                        }
                        else {
                            stmt.bind_null(kAmount);
                        }

                        if (message.present[42])
                            stmt.bind(":merchant", message.fields[42]);
                        else
                            stmt.bind_null(kMerchant);

                        if (message.present[49])
                            stmt.bind(":currency", message.fields[49]);
                        else
                            stmt.bind_null(kCurrency);

                        stmt.bind(":timestamp", timestamp);

                        stmt.step();
                    }

                    // UPDATE response
                    else {
                            if (!message.present[39])
                                throw DatabaseError("Missing outcome code");

                            const auto& outcome = message.fields[39];

                            auto stmt = database_->prepare(R"SQL(
                                UPDATE transactions
                                SET status = :status,
                                    outcome_code = :outcome,
                                    completed_at = :timestamp
                                WHERE stan = :stan
                                AND rrn = :rrn
                                AND transaction_date = :day
                                AND operation = :operation
                                AND (:amount IS NULL OR amount_minor = :amount)
                                AND (:merchant IS NULL OR merchant_ref = RTRIM(:merchant))
                                AND (:currency IS NULL OR currency = :currency)
                                AND status = 'PENDING'
                            )SQL");

                            stmt.bind(":status",
                                outcome == "00" ? "APPROVED" : "DECLINED");

                            stmt.bind(":outcome", outcome);
                            stmt.bind(":timestamp", timestamp);
                            stmt.bind(":stan", stan);
                            stmt.bind(":rrn", rrn);
                            stmt.bind(":day", transaction_date);
                            stmt.bind(":operation", operation);

                            constexpr int kAmount = 8;
                            constexpr int kMerchant = 9;
                            constexpr int kCurrency = 10;

                            if (message.present[4])
                                stmt.bind(":amount",
                                    static_cast<std::int64_t>(
                                        std::stoll(message.fields[4])));
                            else
                                stmt.bind_null(kAmount);

                            if (message.present[42])
                                stmt.bind(":merchant", message.fields[42]);
                            else
                                stmt.bind_null(kMerchant);

                            if (message.present[49])
                                stmt.bind(":currency", message.fields[49]);
                            else
                                stmt.bind_null(kCurrency);

                            stmt.step();

                            if (database_->changes() != 1)
                                throw DatabaseError(
                                    "Missing, duplicate or ambiguous response");
                        }

                    transaction.commit();
                }
                catch (const std::exception&) {
                    log("Transaction persistence failed");
                }
            }

            const auto count = std::count(
                message.present.begin(),
                message.present.end(),
                true
            );

            log(std::string(direction) +
                " ISO8583 MTI=" + message.mti +
                " fields=" + std::to_string(count));
        
       
        }
        catch(const ParseError&) {
            log(std::string(direction) + " unparsed ISO8583 frame");
        }
         pending.erase(0,header_size+length);
    }
}
Session::Session(asio::io_context& io,tcp::endpoint destination)
    : client_(io),authorizer_(io),destination_(destination) {

    const char* db_path = std::getenv("ISO8583_DB_PATH");
    if (db_path && *db_path) {
        try {
            database_ = std::make_unique<Database>(db_path);
            log("Database connection established");
        }
        catch (const std::exception&) {
            log("Database connection failed");
        }
    }
    }
tcp::socket& Session::client(){return client_;}
void Session::start() {
    boost::system::error_code error;
    authorizer_.connect(destination_,error);
    if(error){log("Authorizer connection failed: "+error.message());stop();return;}
    read_client();read_authorizer();
}
void Session::read_client() {
    auto self=shared_from_this();
    client_.async_read_some(asio::buffer(to_authorizer_),[self](const boost::system::error_code& error,std::size_t bytes){
        if(self->stopped_)return;
        if(error==asio::error::eof){self->client_eof_=true;self->half_close(self->authorizer_);self->finish_if_done();}
        else if(error){self->stop();}
        else {
            self->observe_frames(self->pending_requests_,self->to_authorizer_.data(),bytes,"request");
            asio::async_write(self->authorizer_,asio::buffer(self->to_authorizer_.data(),bytes),[self](const boost::system::error_code& write_error,std::size_t){
                if(write_error)self->stop();
                else if(!self->stopped_)self->read_client();
            });
        }
    });
}
void Session::read_authorizer() {
    auto self=shared_from_this();
    authorizer_.async_read_some(asio::buffer(to_client_),[self](const boost::system::error_code& error,std::size_t bytes){
        if(self->stopped_)return;
        if(error==asio::error::eof){self->authorizer_eof_=true;self->half_close(self->client_);self->finish_if_done();}
        else if(error){self->stop();}
        else {
            self->observe_frames(self->pending_responses_,self->to_client_.data(),bytes,"response");
            asio::async_write(self->client_,asio::buffer(self->to_client_.data(),bytes),[self](const boost::system::error_code& write_error,std::size_t){
                if(write_error)self->stop();
                else if(!self->stopped_)self->read_authorizer();
            });
        }
    });
}
void Session::half_close(tcp::socket& socket) {
    boost::system::error_code ignored;
    socket.shutdown(tcp::socket::shutdown_send,ignored);
}
void Session::finish_if_done(){if(client_eof_ && authorizer_eof_)stop();}
void Session::stop(){
    if(stopped_)return;
    stopped_=true;
    boost::system::error_code ignored;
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
}
