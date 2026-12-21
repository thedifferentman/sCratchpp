// Native end of the private stream protocol. stdin/stdout carry framed
// messages only. No filenames, executable names or host addresses cross it.
#include "../runtime/stdlib/host/protocol.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {
using namespace scrpp_wire;
using IOS = std::ios_base;
constexpr int limit = 200000;

std::string hex(const std::string& s) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(2*s.size());
    for (unsigned char c : s) {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}
std::string decode(const std::string& s) {
    auto digit = [](char c) {
        if (c >= '0' && c <= '9') return c-'0';
        if (c >= 'a' && c <= 'f') return c-'a'+10;
        throw std::runtime_error("invalid hex");
    };
    if (s.size()%2 || s.size()>2*limit) throw std::runtime_error("invalid payload length");
    std::string bytes;
    for (size_t i=0; i<s.size(); i+=2) bytes += char(16*digit(s[i])+digit(s[i+1]));
    return bytes;
}

// Do not confuse terminal EOF with the end of the control pipe. Request
// another chunk only when the native extractor needs it, retaining lookahead.
class Input : public std::streambuf {
    std::string chunk;
    bool ended = false;
    int_type underflow() override {
        if (ended) return traits_type::eof();
        std::cout << "input\n" << std::flush;
        std::string line;
        if (!std::getline(std::cin,line) || line.empty()) {
            ended=true;
            return traits_type::eof();
        }
        chunk=decode(line);
        setg(chunk.data(),chunk.data(),chunk.data()+chunk.size());
        return traits_type::to_int_type(chunk[0]);
    }
};

// libc++ guest bits differ from e.g. the libstdc++ host layout.
constexpr IOS::fmtflags formats[] = {
    IOS::boolalpha, IOS::dec, IOS::fixed, IOS::hex, IOS::internal,
    IOS::left, IOS::oct, IOS::right, IOS::scientific, IOS::showbase,
    IOS::showpoint, IOS::showpos, IOS::skipws, IOS::unitbuf, IOS::uppercase
};
constexpr IOS::iostate states[] = {IOS::badbit,IOS::eofbit,IOS::failbit};
template<class T, size_t N> int encode(T value,const T (&bits)[N]) {
    int v=0;
    for(size_t i=0;i<N;++i) if(value & bits[i]) v|=1<<i;
    return v;
}
template<class T, size_t N> T convert(int v,const T (&bits)[N]) {
    T result{};
    for(size_t i=0;i<N;++i) if(v & (1<<i)) result|=bits[i];
    return result;
}

struct Streams {
    Input buffer;
    std::istream in{&buffer};
    std::ostringstream out[3];
    std::ios& stream(int fd) {
        if(fd<0 || fd>3) throw std::runtime_error("invalid stream");
        if(!fd) return in;
        return out[fd-1];
    }
    Streams() {out[1] << std::unitbuf;}
    template<class T> void scalar(int fd,std::string& data) {
        if(data.size()!=sizeof(T)) throw std::runtime_error("invalid scalar");
        T v{};
        std::memcpy(&v,data.data(),sizeof v);
        if(fd) out[fd-1]<<v;
        else {
            in>>v;
            std::memcpy(data.data(),&v,sizeof v);
        }
    }
    void execute(int id,int fd,int op,int n,int arg,std::string data) {
        auto& io=stream(fd);
        auto& os=out[fd ? fd-1 : 0];
        int r=0;
        if(n<0 || n>limit) throw std::runtime_error("invalid size");
        switch(op) {
        case boolean:
            if(data.size()!=1) throw std::runtime_error("invalid bool");
            data[0]=!!data[0]; scalar<bool>(fd,data); break;
        case character: scalar<char>(fd,data); break;
        case i16: scalar<int16_t>(fd,data); break;
        case u16: scalar<uint16_t>(fd,data); break;
        case i32: scalar<int32_t>(fd,data); break;
        case u32: scalar<uint32_t>(fd,data); break;
        case i64: scalar<int64_t>(fd,data); break;
        case u64: scalar<uint64_t>(fd,data); break;
        case f32: scalar<float>(fd,data); break;
        case f64: scalar<double>(fd,data); break;
        case pointer: scalar<void*>(fd,data); break;
        case text: os<<data; break;
        case quoted_out: os<<std::quoted(data,char(arg),char(arg>>8)); break;
        case raw:
            if(fd) os.write(data.data(),data.size());
            else { data.resize(n); in.read(data.data(),n); data.resize(in.gcount()); }
            break;
        case available:
            data.resize(n);
            r=int(in.readsome(data.data(),n));
            data.resize(r);
            break;
        case flush: os.flush(); break;
        case word: if(in.good()) in>>data; else {in.setstate(IOS::failbit);r=-1;} break;
        case quoted_in: in>>std::quoted(data,char(arg),char(arg>>8)); break;
        case line:
            if(in.good()) std::getline(in,data,char(arg));
            else {in.setstate(IOS::failbit);r=-1;}
            break;
        case get: r=in.get(); break;
        case peek: r=in.peek(); break;
        case ignore: in.ignore(n==limit ? std::numeric_limits<std::streamsize>::max() : n,arg); break;
        case putback: in.putback(char(arg)); break;
        case unget: in.unget(); break;
        case ws: in>>std::ws; break;
        case getbuf: case linebuf: case sized_word: {
            std::vector<char> b(n+1);
            if(!n) in.setstate(IOS::failbit);
            else if(op==getbuf) in.get(b.data(),n,char(arg));
            else if(op==linebuf) in.getline(b.data(),n,char(arg));
            else {
                in.width(in.width()>0 ? std::min<std::streamsize>(n,in.width()) : n);
                in>>b.data();
            }
            if(n) {
                size_t bytes=std::strlen(b.data());
                if(op!=sized_word) {
                    bytes=size_t(in.gcount());
                    if(op==linebuf && in.good() && bytes) --bytes; // consumed delimiter
                }
                data.assign(b.data(),std::min(bytes+1,size_t(n)));
            }
            break;
        }
        case count: r=int(in.gcount()); break;
        case state: break;
        case clear: io.clear(convert(arg,states)); break;
        case setstate: io.setstate(convert(arg,states)); break;
        case sync: r=in.sync(); break;
        case flags: r=encode(io.flags(),formats); if(n) io.flags(convert(arg,formats)); break;
        case setflags: r=encode(io.flags(),formats); io.setf(convert(arg,formats),convert(n,formats)); break;
        case unsetflags: io.unsetf(convert(arg,formats)); break;
        case width: r=int(io.width()); if(n) io.width(std::clamp(arg,0,limit)); break;
        case precision: r=int(io.precision()); if(n) io.precision(std::clamp(arg,0,limit)); break;
        case fill: r=static_cast<unsigned char>(io.fill()); if(n) io.fill(char(arg)); break;
        case base: io.setf(arg==16 ? IOS::hex : arg==8 ? IOS::oct : arg==10 ? IOS::dec : IOS::fmtflags{},IOS::basefield); break;
        case copyfmt: io.copyfmt(stream(arg)); break;
        default: throw std::runtime_error("invalid stream operation");
        }
        if(fd) {data=os.str();os.str("");}
        if(!fd && (op==word || op==line || op==quoted_in) && data.size()>size_t(n)) {
            io.setstate(IOS::failbit);
            data.clear();
            r=-1;
        }
        if(data.size()>limit) {io.setstate(IOS::failbit);data.clear();}
        if(id || !data.empty())
            std::cout<<id<<' '<<fd<<' '<<encode(io.rdstate(),states)<<' '<<r<<' '<<hex(data)<<'\n'<<std::flush;
    }
};
}
int main() {
    std::ios::sync_with_stdio(false);
    Streams streams;
    std::string line;
    try {
        while(std::getline(std::cin,line)) {
            std::istringstream request(line);
            int id,fd,op,n,arg;
            if(!(request>>id>>fd>>op>>n>>arg)) return 2;
            if(id==-1) {std::cout<<"-1\n"<<std::flush;continue;}
            std::string data;
            request>>data;
            streams.execute(id,fd,op,n,arg,decode(data));
        }
    } catch(const std::exception& e) {
        std::cerr<<"scratch-io: "<<e.what()<<'\n';
        return 1;
    }
}
