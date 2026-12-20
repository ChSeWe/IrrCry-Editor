#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <span>
#include <string>
#include <vector>
namespace irrcry::core {
class Sha256 final {
public:
 void update(std::span<const std::byte> data){for(auto b:data){buffer_[bufferSize_++]=std::to_integer<std::uint8_t>(b);bitLength_+=8;if(bufferSize_==64){transform();bufferSize_=0;}}}
 [[nodiscard]]std::array<std::uint8_t,32> finish(){const auto originalBits=bitLength_;buffer_[bufferSize_++]=0x80;if(bufferSize_>56){while(bufferSize_<64)buffer_[bufferSize_++]=0;transform();bufferSize_=0;}while(bufferSize_<56)buffer_[bufferSize_++]=0;for(int i=7;i>=0;--i)buffer_[bufferSize_++]=std::uint8_t(originalBits>>(i*8));transform();std::array<std::uint8_t,32>out{};for(std::size_t i=0;i<8;++i)for(int j=0;j<4;++j)out[i*4+j]=std::uint8_t(state_[i]>>(24-j*8));return out;}
 [[nodiscard]]static std::string hex(std::span<const std::byte>d){Sha256 s;s.update(d);auto h=s.finish();std::ostringstream o;o<<std::hex<<std::setfill('0');for(auto b:h)o<<std::setw(2)<<unsigned(b);return o.str();}
private:
 static constexpr std::array<std::uint32_t,64>K{{0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2}};
 static std::uint32_t rotr(std::uint32_t x,unsigned n){return(x>>n)|(x<<(32-n));}
 void transform(){std::uint32_t w[64]{};for(int i=0;i<16;++i)w[i]=(std::uint32_t(buffer_[i*4])<<24)|(std::uint32_t(buffer_[i*4+1])<<16)|(std::uint32_t(buffer_[i*4+2])<<8)|buffer_[i*4+3];for(int i=16;i<64;++i){auto s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);auto s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;}auto a=state_[0],b=state_[1],c=state_[2],d=state_[3],e=state_[4],f=state_[5],g=state_[6],h=state_[7];for(int i=0;i<64;++i){auto S1=rotr(e,6)^rotr(e,11)^rotr(e,25);auto ch=(e&f)^(~e&g);auto t1=h+S1+ch+K[i]+w[i];auto S0=rotr(a,2)^rotr(a,13)^rotr(a,22);auto maj=(a&b)^(a&c)^(b&c);auto t2=S0+maj;h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}state_[0]+=a;state_[1]+=b;state_[2]+=c;state_[3]+=d;state_[4]+=e;state_[5]+=f;state_[6]+=g;state_[7]+=h;}
 std::array<std::uint32_t,8>state_{{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}};std::array<std::uint8_t,64>buffer_{};std::size_t bufferSize_{};std::uint64_t bitLength_{};
};
} // namespace irrcry::core
