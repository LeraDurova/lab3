#include "server.hpp"
#include "server_log.hpp"
#include "utf8_console.hpp"

#include <boost/asio.hpp>
#include <boost/asio/steady_timer.hpp>

#include <cctype>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
namespace {
std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}
bool try_calculator(const std::string& line, std::string& out) {
    std::istringstream iss(line);
    double a = 0, b = 0;
    char op = 0;
    iss >> a >> op >> b;
    if (iss.fail()) return false;
    iss >> std::ws;
    if (!iss.eof()) return false;
    if (op != '+' && op != '-' && op != '*' && op != '/') return false;
    std::ostringstream oss;
    if (op == '/') {
        if (b == 0.0) {
            out = "Ошибка: деление на ноль";
            return true;
        }
        oss << std::fixed << std::setprecision(2) << (a / b);
    } else if (op == '+') {
        oss << (a + b);
    } else if (op == '-') {
        oss << (a - b);
    } else {
        oss << (a * b);
    }
    out = oss.str();
    return true;
}
bool try_average(const std::string& line, std::string& out) {
    std::istringstream iss(line);
    double x = 0;
    double sum = 0;
    std::size_t cnt = 0;
    while (iss >> x) {
        sum += x;
        ++cnt;
    }
    if (cnt == 0) return false;
    if (iss.fail() && !iss.eof()) return false;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << "Среднее: " << (sum / static_cast<double>(cnt));
    out = oss.str();
    return true;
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
                line = trim(line);
                append_log("[<-] запрос: " + (line.empty() ? "(пусто)" : line));
                handle_request(line);
            });
    }
    void append_log(const std::string& msg) {
        lab3_log_event(log_strand_, log_, "[" + client_id_ + "] " + msg);
    }
    void handle_request(const std::string& line) {
        auto self = shared_from_this();
        if (line.empty()) {
            do_write("\n");
            return;
        }

        if (line.rfind("remind ", 0) == 0) {
            std::istringstream iss(line);
            std::string cmd;
            int sec = 0;
            iss >> cmd >> sec;
            if (iss.fail() || sec < 0) {
                append_log("[!] ошибка формата remind");
                do_write("Ошибка: remind\n");
                return;
            }
            std::string rest;
            std::getline(iss, rest);
            rest = trim(rest);
            auto ack = std::make_shared<std::string>(
                "Напоминание будет через " + std::to_string(sec) + " секунд\n");
            append_log("remind scheduled " + std::to_string(sec) + "s: " + rest);
            boost::asio::async_write(socket_, boost::asio::buffer(*ack),
                [this, self, sec, rest, ack](const boost::system::error_code& ec, std::size_t) {
                    if (ec) return;
                    auto timer = std::make_shared<boost::asio::steady_timer>(socket_.get_executor());
                    timer->expires_after(std::chrono::seconds(sec));
                    timer->async_wait(
                        [this, self, timer, rest](const boost::system::error_code& ec2) {
                            if (ec2) return;
                            std::string msg = rest.empty() ? "\n" : (rest + "\n");
                            append_log("remind fired: " + trim(rest));
                            boost::asio::async_write(socket_, boost::asio::buffer(msg),
                                [this, self](const boost::system::error_code& ec3, std::size_t) {
                                    if (!ec3) do_read();
                                });
                        });
                });
            return;
        }

        std::string calc_out;
        if (try_calculator(line, calc_out)) {
            append_log("calc " + line + " -> " + calc_out);
            do_write(calc_out + "\n");
            return;
        }

        std::string avg_out;
        if (try_average(line, avg_out)) {
            boost::asio::post(io_, [this, self, avg_out] {
                append_log("[*] среднее вычислено: " + avg_out);
                boost::asio::dispatch(socket_.get_executor(),
                    [this, self, avg_out] { do_write(avg_out + "\n"); });
            });
            return;
        }

        append_log("[!] неизвестная команда");
        do_write("Ошибка: неизвестная команда\n");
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

void run_server(unsigned short port, int num_threads) {
    try {
        lab3_setup_console_utf8();
        boost::asio::io_context io;
        boost::asio::signal_set signals(io, SIGINT);
        signals.async_wait([&io](const boost::system::error_code& ec, int) {
            if (!ec)
                io.stop();
        });
        Server srv(io, port);
        (void)num_threads;
        std::cout << "listening " << port << " (tasks 1-3)" << std::endl;
        io.run();
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
    }
}
