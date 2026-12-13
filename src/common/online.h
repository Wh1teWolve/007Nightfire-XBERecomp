#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct sockaddr_in;

// The way to the other PCs of a LAN match played over the internet. The room server (server/) knows a match by a code
// and tells its PCs of each other; they then send to each other's addresses until something comes through, which opens
// the way past most routers. Until it does, and where it never does, the server passes the packets on. With hide_address,
// as it is by default, no PC is told where this one is and the server passes everything on. For lan.cpp each of the
// others is one made-up address, whichever way its packets go.
namespace online {

enum class State { Off, Connecting, Ready, Failed };
enum class Problem { None, Unreachable, NoGame, Full, OtherVersion };

void Host(const std::string& version);
void Join(const std::string& code, const std::string& version);
void Leave();
bool On();
State Now();
Problem Why();
std::string Code();  // the room's, empty until the server gave one

std::optional<std::string> CleanCode(const std::string& typed);  // as the rooms have them, none if it is not one

sockaddr_in HostAddress();  // the host's, for a guest

// lan.cpp's thread, with its socket (a SOCKET: menus that cannot have winsock2.h include this too)
void Tick(uintptr_t s);
bool Send(uintptr_t s, const sockaddr_in& to, const char* data, size_t size);  // false: to is not one of ours
// a packet the socket got: false when it is not the match's, else it is decrypted in place and from is who sent it
bool Sort(uintptr_t s, char* data, size_t& size, sockaddr_in& from);
bool TakePassed(std::vector<char>& data, sockaddr_in& from);  // one the server passed on

}  // namespace online
