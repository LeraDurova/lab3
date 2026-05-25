#pragma once

#include <boost/asio.hpp>
#include <iostream>
#include <string>
#include <vector>

inline std::string lab3_endpoint_id(const boost::asio::ip::tcp::socket& socket) {
    boost::system::error_code ec;
    const auto ep = socket.remote_endpoint(ec);
    if (ec)
        return "?";
    return ep.address().to_string() + ":" + std::to_string(ep.port());
}

inline void lab3_log_event(
    boost::asio::strand<boost::asio::io_context::executor_type>& strand,
    std::vector<std::string>& log,
    const std::string& entry) {
    boost::asio::post(strand, [&log, entry] {
        log.push_back(entry);
        std::cout << entry << std::endl;
    });
}
