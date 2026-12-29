#include "../platform.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <string_view>

static std::string HostAddress()
{
	ifaddrs* list = nullptr;
	if (getifaddrs(&list)!=0) return "LAN";
	std::string result = "LAN";
	for (auto* it=list;it;it=it->ifa_next)
	{
		if (!it->ifa_addr || it->ifa_addr->sa_family!=AF_INET || (it->ifa_flags&IFF_LOOPBACK) ||
			!(it->ifa_flags&IFF_UP)) continue;
		// Phones can keep a cellular interface active alongside Wi-Fi.
		const bool wifi = std::string_view(it->ifa_name).starts_with("wl");
		if (wifi || result=="LAN")
			result = inet_ntoa(reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr);
		if (wifi) break;
	}
	freeifaddrs(list);
	return result;
}

const bool platform::needsAddress = true;

bool platform::ValidAddress(const std::string& address)
{
	in_addr ip{};
	return inet_pton(AF_INET,address.c_str(),&ip)==1;
}

std::string platform::Endpoint(int port) { return "UDP port "+std::to_string(port); }
std::string platform::Host(int port) { return HostAddress()+"   /   UDP "+std::to_string(port); }
