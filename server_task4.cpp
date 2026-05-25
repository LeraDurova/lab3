#include "server_task4.hpp"
#include "server_log.hpp"
#include "utf8_console.hpp"

#include <boost/asio.hpp>
#include <boost/asio/steady_timer.hpp>
#include <algorithm>
#include <charconv>
#include <iostream>
#if LAB3_TASK4_ASYNC_VERIFY
#include <chrono>
#include <thread>
#endif
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::uint64_t factorial_int(int n) {
    if (n < 0) return 0;
    std::uint64_t r = 1;
    for (int i = 2; i <= n; ++i) r *= static_cast<std::uint64_t>(i);
    return r;
}

class Session : public std::enable_shared_from_this<Session> {
public:
    Session(boost::asio::ip::tcp::socket socket,
            boost::asio::strand<boost::asio::io_context::executor_type> log_strand,
            boost::asio::io_context& io,
            std::vector<std::string>& log)
        : socket_(std::move(socket))
        , log_strand_(std::move(log_strand))
        , io_(io)
        , log_(log)
        , client_id_(lab3_endpoint_id(socket_))
        , idle_timer_(socket_.get_executor()) {
        idle_timer_.expires_after(std::chrono::seconds(120));
    }

    void start() {
        arm_idle();
        do_read();
    }

private:
    void arm_idle() {
        auto self = shared_from_this();
        idle_timer_.async_wait([this, self](const boost::system::error_code& ec) {
            if (ec == boost::asio::error::operation_aborted) return;
            if (!ec) {
                append_log("[-] таймаут простоя (120 с), соединение закрыто");
                boost::system::error_code ignored;
                socket_.close(ignored);
            }
        });
    }

    void append_log(const std::string& msg) {
        lab3_log_event(log_strand_, log_, "[" + client_id_ + "] " + msg);
    }

    void reset_idle() {
        idle_timer_.cancel();
        idle_timer_.expires_after(std::chrono::seconds(120));
        arm_idle();
    }

    void do_read() {
        auto self = shared_from_this();
        boost::asio::async_read_until(socket_, read_buf_, '\n',
            [this, self](const boost::system::error_code& ec, std::size_t) {
                if (ec) {
                    if (ec != boost::asio::error::operation_aborted)
                        append_log("[-] отключение: " + ec.message());
                    return;
                }
                reset_idle();
                std::istream is(&read_buf_);
                std::string line;
                std::getline(is, line);
                const std::string trimmed = trim(line);
                append_log("[<-] запрос: " + (trimmed.empty() ? "(пусто)" : trimmed));
                handle_request(trimmed);
            });
    }

    void handle_request(const std::string& line) {
        auto self = shared_from_this();
        if (line.empty()) {
            do_write("\n");
            return;
        }
        int n = 0;
        const char* first = line.data();
        const char* last = line.data() + line.size();
        const auto res = std::from_chars(first, last, n);
        if (res.ec != std::errc{} || res.ptr != last) {
            append_log("[!] неверный ввод (ожидается одно целое число)");
            do_write("Ошибка: введите одно целое число\n");
            return;
        }
        append_log("[*] вычисление факториала n=" + std::to_string(n));
        boost::asio::post(io_, [this, self, n, line] {
#if LAB3_TASK4_ASYNC_VERIFY
            std::this_thread::sleep_for(std::chrono::seconds(3));
#endif
            std::uint64_t r = factorial_int(n);
            std::string response = "Factorial: " + std::to_string(r) + "\n";
            append_log("[*] факториал готов: " + line + " -> " + trim(response));
            boost::asio::dispatch(socket_.get_executor(),
                [this, self, response] { do_write(response); });
        });
    }

    void do_write(std::string response) {
        auto self = shared_from_this();
        if (response.empty()) response = "\n";
        auto p = std::make_shared<std::string>(std::move(response));
        boost::asio::async_write(socket_, boost::asio::buffer(*p),
            [this, self, p](const boost::system::error_code& ec, std::size_t) {
                if (ec) {
                    append_log("[-] ошибка отправки: " + ec.message());
                    return;
                }
                std::string sent = trim(*p);
                append_log("[->] ответ: " + (sent.empty() ? "(пусто)" : sent));
                do_read();
            });
    }

    boost::asio::ip::tcp::socket socket_;
    boost::asio::strand<boost::asio::io_context::executor_type> log_strand_;
    boost::asio::io_context& io_;
    std::vector<std::string>& log_;
    std::string client_id_;
    boost::asio::streambuf read_buf_;
    boost::asio::steady_timer idle_timer_;
};

class Server {
public:
    Server(boost::asio::io_context& io, unsigned short port)
        : acceptor_(io, boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), port))
        , log_strand_(boost::asio::make_strand(io.get_executor()))
        , io_(io) {
        do_accept();
    }

private:
    void do_accept() {
        acceptor_.async_accept([this](const boost::system::error_code& ec, boost::asio::ip::tcp::socket socket) {
            if (!ec) {
                const std::string id = lab3_endpoint_id(socket);
                lab3_log_event(log_strand_, log_, "[+] клиент подключился: " + id);
                std::make_shared<Session>(std::move(socket), log_strand_, io_, log_)->start();
            }
            do_accept();
        });
    }

    boost::asio::ip::tcp::acceptor acceptor_;
    boost::asio::strand<boost::asio::io_context::executor_type> log_strand_;
    boost::asio::io_context& io_;
    std::vector<std::string> log_;
};

} // namespace

void run_server_task4(unsigned short port, int num_threads) {
    try {
        lab3_setup_console_utf8();
        boost::asio::io_context io;
        boost::asio::signal_set signals(io, SIGINT);
        signals.async_wait([&io](const boost::system::error_code& ec, int) {
            if (!ec) io.stop();
        });
        Server srv(io, port);
        std::cout << "task4 listening " << port << " threads " << num_threads << std::endl;
        std::vector<std::thread> threads;
        threads.reserve(static_cast<std::size_t>(std::max(1, num_threads)));
        for (int i = 0; i < num_threads; ++i)
            threads.emplace_back([&io] { io.run(); });
        for (auto& t : threads) t.join();
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
    }
}
