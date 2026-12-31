#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace platform {

using Socket = std::intptr_t;
constexpr Socket kNoSocket = -1;

Socket tcp_listen(uint16_t port, std::string &problem);
Socket tcp_connect(const std::string &host, const std::string &port, std::string &problem);
Socket bluetooth_listen(uint8_t channel);
Socket bluetooth_connect(const uint8_t (&mac)[6], uint8_t channel, std::string &problem);
Socket accept_from(Socket listener, std::string &name);
void prepare(Socket socket, bool tcp);
bool write_all(Socket socket, const uint8_t *data, int size);
int read_some(Socket socket, uint8_t *data, int size);
bool readable(Socket socket, int milliseconds);
int connect_progress(Socket socket, std::string &problem);
void drop(Socket &socket);
bool bluetooth_supported();
std::vector<std::string> ip_addresses();
std::vector<std::string> bluetooth_addresses();

}
