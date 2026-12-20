#include "network/UdpSocket.h"

#include <algorithm>
#include <limits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace irrcry::network {
namespace {
#ifdef _WIN32
using SocketLength = int;
void setError(std::string* out,const char* msg){if(out)*out=std::string(msg)+" (Winsock error "+std::to_string(WSAGetLastError())+")";}
#else
using SocketLength = socklen_t;
void setError(std::string* out,const char* msg){if(out)*out=std::string(msg)+" (errno "+std::to_string(errno)+")";}
#endif
}

UdpSocket::~UdpSocket(){close();}
UdpSocket::UdpSocket(UdpSocket&& other) noexcept:m_socket(other.m_socket),m_localPort(other.m_localPort),m_winsockStarted(other.m_winsockStarted){other.m_socket=InvalidSocket;other.m_localPort=0;other.m_winsockStarted=false;}
UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {if(this!=&other){close();m_socket=other.m_socket;m_localPort=other.m_localPort;m_winsockStarted=other.m_winsockStarted;other.m_socket=InvalidSocket;other.m_localPort=0;other.m_winsockStarted=false;}return *this;}

bool UdpSocket::bind(std::uint16_t port,const std::string& localAddress,bool nonBlocking,std::string* error){
    close();
#ifdef _WIN32
    WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data)!=0){if(error)*error="WSAStartup failed";return false;}m_winsockStarted=true;
#endif
    const auto s=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
#ifdef _WIN32
    if(s == INVALID_SOCKET){setError(error,"socket() failed");close();return false;}
#else
    if(s < 0){setError(error,"socket() failed");close();return false;}
#endif
    m_socket=static_cast<NativeSocket>(s);
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(port);
    if(inet_pton(AF_INET,localAddress.c_str(),&addr.sin_addr)!=1){if(error)*error="Invalid numeric IPv4 bind address";close();return false;}
    if(::bind(s,reinterpret_cast<const sockaddr*>(&addr),static_cast<SocketLength>(sizeof(addr)))!=0){setError(error,"bind() failed");close();return false;}
#ifdef _WIN32
    if(nonBlocking){u_long mode=1;if(ioctlsocket(s,FIONBIO,&mode)!=0){setError(error,"ioctlsocket(FIONBIO) failed");close();return false;}}
#else
    if(nonBlocking){const int flags=fcntl(s,F_GETFL,0);if(flags<0||fcntl(s,F_SETFL,flags|O_NONBLOCK)<0){setError(error,"fcntl(O_NONBLOCK) failed");close();return false;}}
#endif
    sockaddr_in actual{};SocketLength actualLen=static_cast<SocketLength>(sizeof(actual));
    if(getsockname(s,reinterpret_cast<sockaddr*>(&actual),&actualLen)==0)m_localPort=ntohs(actual.sin_port);
    if (error) error->clear();
    return true;
}

bool UdpSocket::sendTo(const std::string& address,std::uint16_t port,const std::uint8_t* data,std::size_t size,std::string* error){
    if(!isOpen()||(!data&&size>0)||size>65507u){if(error)*error="Invalid UDP socket or payload";return false;}
    sockaddr_in target{};target.sin_family=AF_INET;target.sin_port=htons(port);
    if(inet_pton(AF_INET,address.c_str(),&target.sin_addr)!=1){if(error)*error="Invalid numeric IPv4 destination address";return false;}
#ifdef _WIN32
    const int sent=::sendto(static_cast<SOCKET>(m_socket),reinterpret_cast<const char*>(data),static_cast<int>(size),0,reinterpret_cast<const sockaddr*>(&target),static_cast<int>(sizeof(target)));
#else
    const auto sent=::sendto(static_cast<int>(m_socket),data,size,0,reinterpret_cast<const sockaddr*>(&target),static_cast<SocketLength>(sizeof(target)));
#endif
    if(sent<0||static_cast<std::size_t>(sent)!=size){setError(error,"sendto() failed or sent a partial datagram");return false;}
    if (error) error->clear();
    return true;
}

std::vector<Datagram> UdpSocket::receive(std::size_t maxPackets,std::size_t maxPacketBytes){
    std::vector<Datagram> out;if(!isOpen()||maxPackets==0||maxPacketBytes==0)return out;
    maxPacketBytes=std::min<std::size_t>(maxPacketBytes,65507u);out.reserve(std::min<std::size_t>(maxPackets,64u));
    for(std::size_t i=0;i<maxPackets;++i){
        std::vector<std::uint8_t> buffer(maxPacketBytes);sockaddr_in source{};SocketLength sourceLen=static_cast<SocketLength>(sizeof(source));
#ifdef _WIN32
        const int received=::recvfrom(static_cast<SOCKET>(m_socket),reinterpret_cast<char*>(buffer.data()),static_cast<int>(buffer.size()),0,reinterpret_cast<sockaddr*>(&source),&sourceLen);
        if(received==SOCKET_ERROR){const int e=WSAGetLastError();if(e==WSAEWOULDBLOCK)break;else break;}
#else
        const auto received=::recvfrom(static_cast<int>(m_socket),buffer.data(),buffer.size(),0,reinterpret_cast<sockaddr*>(&source),&sourceLen);
        if(received<0){if(errno==EAGAIN||errno==EWOULDBLOCK)break;else break;}
#endif
        char addr[INET_ADDRSTRLEN]{};if(!inet_ntop(AF_INET,&source.sin_addr,addr,sizeof(addr)))continue;
        buffer.resize(static_cast<std::size_t>(received));out.push_back({addr,ntohs(source.sin_port),std::move(buffer)});
    }
    return out;
}

void UdpSocket::close() noexcept {
    if(m_socket!=InvalidSocket){
#ifdef _WIN32
        closesocket(static_cast<SOCKET>(m_socket));
#else
        ::close(static_cast<int>(m_socket));
#endif
        m_socket=InvalidSocket;
    }
    m_localPort=0;
#ifdef _WIN32
    if(m_winsockStarted){WSACleanup();m_winsockStarted=false;}
#endif
}

} // namespace irrcry::network
