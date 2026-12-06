#pragma once
#include <boost/asio.hpp>
#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include "database.hpp"
#include "policy_engine.hpp"

namespace payment_gateway {
namespace asio = boost::asio;
using tcp = asio::ip::tcp;
struct ParsedMessage;
class Session : public std::enable_shared_from_this<Session> {
public:
    Session(asio::io_context& io, tcp::endpoint destination);
    tcp::socket& client();
    void start();
private:
    using Clock = std::chrono::steady_clock;
    void record_transaction(const ParsedMessage& msg, const char* direction);
    void read_client();
    void read_authorizer();
    void finish_request();
    void stop();
    void observe_frames(std::string& pending, const char* data, std::size_t size, const char* direction);
    void process_request(const ParsedMessage&, std::shared_ptr<std::string> frame);
    void forward_to_authorizer(std::shared_ptr<std::string> buffer);
    void connect_authorizer(std::shared_ptr<std::string> buffer);
    void send_to_authorizer(std::shared_ptr<std::string> buffer);
    void send_decline_client(const ParsedMessage&, const pt::Decision&);
    std::unique_ptr<Database> database_;
    tcp::socket client_;
    tcp::socket authorizer_;
    tcp::endpoint destination_;
    std::array<char,16384> to_authorizer_{};
    std::array<char,16384> to_client_{};
    std::string pending_requests_;
    std::string pending_responses_;
    bool stopped_ = false;
    bool authorizer_connected_ = false;
    bool request_in_progress_ = false;
    pe::policy_engine policy;
    Clock::time_point request_start_;
    asio::steady_timer authorizer_timer_;
    int connection_timeout_ms_ = 3000;
    int response_timeout_ms_ = 5000;
};
void serve_client(tcp::socket::native_handle_type fd, tcp::endpoint destination);
}
