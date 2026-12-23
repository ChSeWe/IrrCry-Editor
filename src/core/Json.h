#pragma once
#include <stdio.h>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace irrcry::core::json {
struct Value {
    using Array=std::vector<Value>; using Object=std::map<std::string,Value,std::less<>>;
    std::variant<std::nullptr_t,bool,double,std::string,Array,Object> data{nullptr};
    Value()=default; Value(std::nullptr_t):data(nullptr){} Value(bool v):data(v){} Value(double v):data(v){} Value(int v):data(double(v)){} Value(std::string v):data(std::move(v)){} Value(const char*v):data(std::string(v)){} Value(Array v):data(std::move(v)){} Value(Object v):data(std::move(v)){}
    [[nodiscard]] bool isObject()const{return std::holds_alternative<Object>(data);} [[nodiscard]] bool isArray()const{return std::holds_alternative<Array>(data);} [[nodiscard]] bool isString()const{return std::holds_alternative<std::string>(data);} [[nodiscard]] bool isNumber()const{return std::holds_alternative<double>(data);} [[nodiscard]] bool isBool()const{return std::holds_alternative<bool>(data);}
    Object& object(){return std::get<Object>(data);} const Object& object()const{return std::get<Object>(data);} Array& array(){return std::get<Array>(data);} const Array& array()const{return std::get<Array>(data);} const std::string& string()const{return std::get<std::string>(data);} double number()const{return std::get<double>(data);} bool boolean()const{return std::get<bool>(data);}
    const Value* get(std::string_view k)const{if(!isObject())return nullptr;auto i=object().find(k);return i==object().end()?nullptr:&i->second;} Value& operator[](std::string k){if(!isObject())data=Object{};return object()[std::move(k)];}
};
struct ParseError:std::runtime_error{std::size_t offset;ParseError(std::string m,std::size_t p):runtime_error(std::move(m)),offset(p){}};
class Parser {
public: explicit Parser(std::string_view s):s_(s){} Value parse(){ws();auto v=value();ws();if(p_!=s_.size())fail("trailing characters");return v;}
private:
 // Nesting guard: project formats are user-editable files, so hostile or corrupted
 // input must fail with ParseError instead of exhausting the stack.
 static constexpr int MaxDepth=256;
 struct DepthGuard final {int& depth;~DepthGuard(){--depth;}};
 std::string_view s_;std::size_t p_{};int depth_{};[[noreturn]]void fail(const char*m)const{throw ParseError(m,p_);}void ws(){while(p_<s_.size()&&(s_[p_]==' '||s_[p_]=='\n'||s_[p_]=='\r'||s_[p_]=='\t'))++p_;}bool take(char c){ws();if(p_<s_.size()&&s_[p_]==c){++p_;return true;}return false;}
 std::string str(){if(!take('"'))fail("expected string");std::string o;while(p_<s_.size()){char c=s_[p_++];if(c=='"')return o;if(static_cast<unsigned char>(c)<0x20)fail("control character in string");if(c!='\\'){o.push_back(c);continue;}if(p_>=s_.size())fail("incomplete escape");c=s_[p_++];switch(c){case '"':case '\\':case '/':o.push_back(c);break;case 'b':o.push_back('\b');break;case 'f':o.push_back('\f');break;case 'n':o.push_back('\n');break;case 'r':o.push_back('\r');break;case 't':o.push_back('\t');break;case 'u':{if(p_+4>s_.size())fail("short unicode escape");unsigned cp=0;for(int i=0;i<4;++i){char h=s_[p_++];int v=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;if(v<0)fail("invalid unicode escape");cp=(cp<<4)|unsigned(v);}if(cp<0x80)o.push_back(char(cp));else if(cp<0x800){o.push_back(char(0xc0|(cp>>6)));o.push_back(char(0x80|(cp&63)));}else{o.push_back(char(0xe0|(cp>>12)));o.push_back(char(0x80|((cp>>6)&63)));o.push_back(char(0x80|(cp&63)));}break;}default:fail("invalid string escape");}}fail("unterminated string");}
 Value value(){ws();if(p_>=s_.size())fail("expected value");char c=s_[p_];if(c=='"')return Value(str());if(c=='{'){if(depth_>=MaxDepth)fail("nesting too deep");DepthGuard guard{depth_};++depth_;++p_;Value::Object o;ws();if(take('}'))return o;for(;;){auto k=str();if(!take(':'))fail("expected colon");o.insert_or_assign(std::move(k),value());if(take('}'))break;if(!take(','))fail("expected comma");}return o;}if(c=='['){if(depth_>=MaxDepth)fail("nesting too deep");DepthGuard guard{depth_};++depth_;++p_;Value::Array a;ws();if(take(']'))return a;for(;;){a.push_back(value());if(take(']'))break;if(!take(','))fail("expected comma");}return a;}if(s_.substr(p_,4)=="true"){p_+=4;return true;}if(s_.substr(p_,5)=="false"){p_+=5;return false;}if(s_.substr(p_,4)=="null"){p_+=4;return nullptr;}const auto start=p_;if(c=='-')++p_;while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;if(p_<s_.size()&&s_[p_]=='.'){++p_;while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;}if(p_<s_.size()&&(s_[p_]=='e'||s_[p_]=='E')){++p_;if(p_<s_.size()&&(s_[p_]=='+'||s_[p_]=='-'))++p_;while(p_<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_])))++p_;}if(start==p_)fail("invalid value");double n{};auto token=s_.substr(start,p_-start);try{n=std::stod(std::string(token));}catch(...){fail("invalid number");}if(!std::isfinite(n))fail("non-finite number");return n;}
};
inline void quote(std::string& out, std::string_view value) {
    out.push_back('"');
    for (const char rawByte : value) {
        const auto byte = static_cast<unsigned char>(rawByte);
        switch (byte) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (byte < 0x20) {
                    char buffer[7];
                    std::sprintf(buffer, "\\u%04x", static_cast<unsigned>(byte));
                    out += buffer;
                } else {
                    out.push_back(rawByte);
                }
                break;
        }
    }
    out.push_back('"');
}
inline void dumpTo(std::string&o,const Value&v,int indent,int depth){const std::string pad(static_cast<std::size_t>(depth*indent),' '),child(static_cast<std::size_t>((depth+1)*indent),' ');if(std::holds_alternative<std::nullptr_t>(v.data))o+="null";else if(v.isBool())o+=v.boolean()?"true":"false";else if(v.isNumber()){char b[64];auto [p,e]=std::to_chars(b,b+64,v.number());o.append(b,p);}else if(v.isString())quote(o,v.string());else if(v.isArray()){o.push_back('[');bool first=true;for(const auto&x:v.array()){if(!first)o.push_back(',');if(indent)o+='\n';o+=child;dumpTo(o,x,indent,depth+1);first=false;}if(!first&&indent){o+='\n';o+=pad;}o.push_back(']');}else{o.push_back('{');bool first=true;for(const auto&[k,x]:v.object()){if(!first)o.push_back(',');if(indent)o+='\n';o+=child;quote(o,k);o+=indent?": ":":";dumpTo(o,x,indent,depth+1);first=false;}if(!first&&indent){o+='\n';o+=pad;}o.push_back('}');}}
inline std::string dump(const Value&v,int indent=2){std::string o;dumpTo(o,v,indent,0);if(indent)o.push_back('\n');return o;}
inline bool asString(const Value*v,std::string&out){if(!v||!v->isString())return false;out=v->string();return true;}
inline bool asUInt(const Value*v,std::uint32_t&out){if(!v||!v->isNumber()||v->number()<0||v->number()>4294967295.0||std::floor(v->number())!=v->number())return false;out=static_cast<std::uint32_t>(v->number());return true;}
} // namespace irrcry::core::json
