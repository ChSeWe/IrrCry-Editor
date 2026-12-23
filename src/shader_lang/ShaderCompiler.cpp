#include "shader_lang/ShaderCompiler.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <unordered_map>

namespace irrcry::shader { namespace {
enum class TK { Id, Number, String, Symbol, End };
struct Token { TK kind;std::string text;std::size_t start{},end{},line{1},col{1}; };
class Lexer {
public:explicit Lexer(std::string_view s):s_(s){} bool run(std::vector<Token>&out,Diagnostic&d){while(p_<s_.size()){if(!skip(d))return false;if(p_>=s_.size())break;const auto start=p_,line=line_,col=col_;char c=s_[p_];if(std::isalpha(static_cast<unsigned char>(c))||c=='_'){advance();while(p_<s_.size()&&(std::isalnum(static_cast<unsigned char>(s_[p_]))||s_[p_]=='_'))advance();out.push_back({TK::Id,std::string(s_.substr(start,p_-start)),start,p_,line,col});}else if(std::isdigit(static_cast<unsigned char>(c))||(c=='.'&&p_+1<s_.size()&&std::isdigit(static_cast<unsigned char>(s_[p_+1])))){advance();while(p_<s_.size()&&(std::isalnum(static_cast<unsigned char>(s_[p_]))||s_[p_]=='.'||s_[p_]=='+'||s_[p_]=='-')){char q=s_[p_];if((q=='+'||q=='-')&&s_[p_-1]!='e'&&s_[p_-1]!='E')break;advance();}out.push_back({TK::Number,std::string(s_.substr(start,p_-start)),start,p_,line,col});}else if(c=='"'||c=='\''){const char quote=c;advance();bool done=false;while(p_<s_.size()){char q=s_[p_];advance();if(q=='\\'){if(p_<s_.size())advance();}else if(q==quote){done=true;break;}}if(!done){d={line,col,"unterminated string literal"};return false;}out.push_back({TK::String,std::string(s_.substr(start,p_-start)),start,p_,line,col});}else{advance();if(p_<s_.size()){std::string_view op=s_.substr(start,2);if(op=="=="||op=="!="||op=="<="||op==">="||op=="&&"||op=="||"||op=="++"||op=="--"||op=="+="||op=="-="||op=="*="||op=="/="||op=="->")advance();}out.push_back({TK::Symbol,std::string(s_.substr(start,p_-start)),start,p_,line,col});}}
out.push_back({TK::End,"",s_.size(),s_.size(),line_,col_});return true;}
private:std::string_view s_;std::size_t p_{},line_{1},col_{1};void advance(){if(s_[p_++]=='\n'){++line_;col_=1;}else ++col_;}bool skip(Diagnostic&diagnostic){for(;;){while(p_<s_.size()&&std::isspace(static_cast<unsigned char>(s_[p_])))advance();if(p_+1<s_.size()&&s_[p_]=='/'&&s_[p_+1]=='/'){while(p_<s_.size()&&s_[p_]!='\n')advance();continue;}if(p_+1<s_.size()&&s_[p_]=='/'&&s_[p_+1]=='*'){const auto ln=line_,cl=col_;advance();advance();bool end=false;while(p_+1<s_.size()){if(s_[p_]=='*'&&s_[p_+1]=='/'){advance();advance();end=true;break;}advance();}if(!end){diagnostic={ln,cl,"unterminated block comment"};return false;}continue;}break;}return true;}
};
class Parser {
public:Parser(std::string_view s,Target t,CompileOptions options={}):source_(s),target_(t),options_(std::move(options)){}Result run(){Result r;r.target=target_;std::vector<Token>tokens;Lexer lex(source_);if(!lex.run(tokens,r.diagnostic))return r;ts_=std::move(tokens);while(!end()){
    bool ok=false;
    if(match("shader_type")) ok=parseShaderType(r);
    else if(match("render_mode")) ok=parseModes(r);
    else if(match("uniform")) ok=parseUniform(r);
    else if(peek("void")) ok=parseFunction();
    else {error("unexpected top-level declaration; expected shader_type, render_mode, uniform or void function");ok=false;}
    if(!ok){if(r.diagnostic.message.empty())r.diagnostic=diag_;return r;}
}
if(!seenType_){setError(r,"missing shader_type declaration",1,1);return r;}if(!hasVertex_&&!hasFragment_){setError(r,"shader must define void vertex() or void fragment()",1,1);return r;}if(hasVertex_&&hasFragment_&&vertexBody_.empty()&&fragmentBody_.empty()){setError(r,"empty shader stages",1,1);return r;}
if(!validateStage(vertexBody_,true,r) || !validateStage(fragmentBody_,false,r)) return r;
try{r.vertexSource=emitVertex(r);r.fragmentSource=emitFragment(r);}catch(const std::exception& e){r.diagnostic={1,1,e.what()};return r;}r.success=true;return r;}
private:std::string_view source_;Target target_;CompileOptions options_;std::vector<Token>ts_;std::size_t i_{};bool seenType_{},hasVertex_{},hasFragment_{};std::string vertexBody_,fragmentBody_;
const Token&cur()const{return ts_[i_];}bool end()const{return cur().kind==TK::End;}bool peek(std::string_view s)const{return cur().text==s;}bool match(std::string_view s){if(peek(s)){++i_;return true;}return false;}bool need(std::string_view s){if(match(s))return true;error(std::string("expected '")+std::string(s)+"'");return false;}void error(std::string m){if(diag_.message.empty())diag_={cur().line,cur().col,std::move(m)};}Diagnostic diag_{};
void setError(Result&r,std::string m,std::size_t l,std::size_t c){r.diagnostic={l,c,std::move(m)};}
bool validateStage(const std::string& body,bool vertex,Result& r){
    std::vector<Token> tokens; Diagnostic lexError; Lexer lex(body); if(!lex.run(tokens,lexError)){r.diagnostic=lexError;return false;}
    static const std::set<std::string> fragmentOnly{"ALBEDO","METALLIC","SPECULAR","ROUGHNESS","EMISSION","ALPHA","OPACITY_MASK","AMBIENT_OCCLUSION","NORMAL_MAP","VIEW"};
    static const std::set<std::string> vertexOnly{"VERTEX","WORLD_POSITION"};
    static const std::set<std::string> spatialOnly{"METALLIC","SPECULAR","ROUGHNESS","EMISSION","NORMAL_MAP","VIEW"};
    for(const auto&t:tokens){if(t.kind!=TK::Id)continue;
        if(vertex&&fragmentOnly.contains(t.text)){r.diagnostic={t.line,t.col,t.text+" is only available in fragment()"};return false;}
        if(!vertex&&vertexOnly.contains(t.text)){r.diagnostic={t.line,t.col,t.text+" is only available in vertex() in this compiler profile"};return false;}
        if(spatialOnly.contains(t.text)&&r.type!=ShaderType::Spatial){r.diagnostic={t.line,t.col,t.text+" is only available for shader_type spatial"};return false;}
        if(t.text=="SCREEN_UV"&&(r.type!=ShaderType::CanvasItem||vertex)){r.diagnostic={t.line,t.col,"SCREEN_UV is only supported in fragment() for canvas_item shaders"};return false;}
        if(t.text=="NORMAL_MAP"&&vertex){r.diagnostic={t.line,t.col,"NORMAL_MAP cannot be written in vertex()"};return false;}
    }
    return true;
}
bool parseShaderType(Result&r){if(seenType_){error("duplicate shader_type");r.diagnostic=diag_;return false;}seenType_=true;if(cur().kind!=TK::Id){error("expected shader type");r.diagnostic=diag_;return false;}if(cur().text=="spatial")r.type=ShaderType::Spatial;else if(cur().text=="canvas_item")r.type=ShaderType::CanvasItem;else if(cur().text=="particles")r.type=ShaderType::Particles;else{error("unknown shader type '"+cur().text+"'");r.diagnostic=diag_;return false;}++i_;if(!need(";")){r.diagnostic=diag_;return false;}return true;}
bool parseModes(Result&r){if(!r.renderModes.empty()){error("duplicate render_mode declaration");r.diagnostic=diag_;return false;}static const std::set<std::string>allowed{"unshaded","blend_add","blend_mix","blend_mul","cull_disabled","cull_back","depth_draw_opaque","depth_draw_never","depth_test_disabled","skip_vertex_transform"};while(!end()&&!peek(";")){if(cur().kind!=TK::Id){error("expected render mode name");r.diagnostic=diag_;return false;}auto mode=cur().text;++i_;if(!allowed.contains(mode)){error("unsupported render mode '"+mode+"'");r.diagnostic=diag_;return false;}if(!r.renderModes.empty())r.renderModes+=",";r.renderModes+=mode;if(match(","))continue;if(!peek(";")){error("expected ',' or ';' after render mode");r.diagnostic=diag_;return false;}}if(!need(";")){r.diagnostic=diag_;return false;}return true;}
static bool validStaticLiteral(std::string_view value, std::string_view type){
    if(type=="bool") return value=="true"||value=="false"||value=="0"||value=="1";
    if(type!="int"&&type!="float") return false;
    if(value.empty()) return false;
    std::size_t i=(value[0]=='-'||value[0]=='+')?1:0; bool digit=false;
    for(;i<value.size();++i){const char c=value[i];if(c>='0'&&c<='9'){digit=true;continue;}if(type=="float"&&(c=='.'||c=='e'||c=='E'||c=='+'||c=='-'))continue;return false;}
    return digit;
}
bool parseUniform(Result&r){if(cur().kind!=TK::Id){error("expected uniform type");r.diagnostic=diag_;return false;}Uniform u;u.type=cur().text;++i_;static const std::set<std::string>types{"float","int","bool","vec2","vec3","vec4","mat3","mat4","sampler2D"};if(!types.contains(u.type)){error("unsupported uniform type '"+u.type+"'");r.diagnostic=diag_;return false;}if(cur().kind!=TK::Id){error("expected uniform name");r.diagnostic=diag_;return false;}u.name=cur().text;++i_;if(match(":")){std::ostringstream hint;while(!end()&&!peek("=")&&!peek(";")){hint<<cur().text;++i_;}u.hint=hint.str();}if(match("=")){const auto start=cur().start;int paren=0;std::size_t last=start;while(!end()&&!peek(";") ){if(peek("(")||peek("["))++paren;else if(peek(")")||peek("]"))--paren;if(paren<0){error("unbalanced uniform initializer");r.diagnostic=diag_;return false;}last=cur().end;++i_;}if(last>start)u.defaultValue=std::string(source_.substr(start,last-start));}if(!need(";")){r.diagnostic=diag_;return false;}
if(!u.hint.empty()){
    std::vector<std::string> hints;std::size_t begin=0;int depth=0;
    for(std::size_t pos=0;pos<u.hint.size();++pos){if(u.hint[pos]=='(')++depth;else if(u.hint[pos]==')')--depth;else if(u.hint[pos]==','&&depth==0){hints.emplace_back(u.hint.substr(begin,pos-begin));begin=pos+1;}}
    hints.emplace_back(u.hint.substr(begin));
    u.tierStatic=std::find(hints.begin(),hints.end(),"tier_static")!=hints.end();
    if(u.tierStatic && u.type!="bool" && u.type!="int" && u.type!="float"){error("tier_static is only supported for bool, int and float uniforms");r.diagnostic=diag_;return false;}
    for(const auto& hint:hints){
        const bool range=hint.starts_with("hint_range(")&&hint.ends_with(")")&&hint.find(',')!=std::string::npos;
        const bool color=hint=="source_color";
        const bool tierStatic=hint=="tier_static";
        const bool samplerHint=hint=="filter_linear"||hint=="filter_nearest"||hint=="filter_linear_mipmap"||hint=="filter_nearest_mipmap"||hint=="repeat_enable"||hint=="repeat_disable";
        if(!(range&&(u.type=="float"||u.type=="int")) && !(color&&(u.type=="vec3"||u.type=="vec4")) && !(samplerHint&&u.type=="sampler2D") && !(tierStatic&&(u.type=="bool"||u.type=="int"||u.type=="float"))){error("unsupported or type-incompatible uniform hint '"+hint+"'");r.diagnostic=diag_;return false;}
    }
}
if(std::any_of(r.uniforms.begin(),r.uniforms.end(),[&](const Uniform&x){return x.name==u.name;})){error("duplicate uniform '"+u.name+"'");r.diagnostic=diag_;return false;}r.uniforms.push_back(std::move(u));return true;}
bool parseFunction(){const auto startToken=i_;++i_;if(cur().kind!=TK::Id){error("expected function name");return false;}auto name=cur().text;++i_;if(!need("("))return false;if(!need(")"))return false;if(!need("{"))return false;const auto bodyStart=cur().start;int depth=1;std::size_t bodyEnd=bodyStart;while(!end()&&depth){if(match("{")){++depth;continue;}if(match("}")){--depth;if(!depth){bodyEnd=ts_[i_-1].start;break;}continue;}bodyEnd=cur().end;++i_;}if(depth){error("unterminated function body");return false;}auto body=std::string(source_.substr(bodyStart,bodyEnd-bodyStart));if(name=="vertex"){if(hasVertex_){error("duplicate vertex() function");return false;}hasVertex_=true;vertexBody_=std::move(body);}else if(name=="fragment"){if(hasFragment_){error("duplicate fragment() function");return false;}hasFragment_=true;fragmentBody_=std::move(body);}else{error("only vertex() and fragment() entry points are supported in this .eshader version");return false;}(void)startToken;return true;}
std::string translate(std::string body,bool vertex,bool legacy){static const std::unordered_map<std::string,std::string>common{{"TIME","irrcry_time"},{"PI","3.14159265358979323846"},{"TAU","6.28318530717958647692"},{"SCREEN_UV","irrcry_screen_uv"},{"texture","texture"}};static const std::unordered_map<std::string,std::string>vert{{"VERTEX","irrcry_vertex"},{"NORMAL","irrcry_normal"},{"WORLD_POSITION_OFFSET","irrcry_world_position_offset"},{"WORLD_POSITION","irrcry_world_position"},{"UV","irrcry_uv"},{"COLOR","irrcry_color"}};static const std::unordered_map<std::string,std::string>frag{{"ALBEDO","irrcry_albedo"},{"METALLIC","irrcry_metallic"},{"SPECULAR","irrcry_specular"},{"ROUGHNESS","irrcry_roughness"},{"EMISSION","irrcry_emission"},{"ALPHA","irrcry_alpha"},{"OPACITY_MASK","irrcry_opacity_mask"},{"AMBIENT_OCCLUSION","irrcry_ambient_occlusion"},{"NORMAL_MAP","irrcry_normal_map"},{"NORMAL","irrcry_normal_varying"},{"VIEW","irrcry_view"},{"UV","irrcry_uv"},{"COLOR","irrcry_color"}};
 std::vector<Token>ts;Diagnostic d;Lexer lex(body);if(!lex.run(ts,d))return body;std::string out;std::size_t pos=0;for(auto&t:ts){if(t.kind==TK::End)break;out.append(body,pos,t.start-pos);std::string replacement=t.text;if(t.kind==TK::Id){auto&map=vertex?vert:frag;if(auto it=map.find(t.text);it!=map.end())replacement=it->second;else if(auto cit=common.find(t.text);cit!=common.end())replacement=cit->second;else if(legacy&&t.text=="texture")replacement="texture2D";}out+=replacement;pos=t.end;}out.append(body,pos,std::string::npos);return out;}
std::string version()const{return target_==Target::LegacyGL21?"#version 120\n":"#version 330 core\n";}
std::string uniformDecls(const Result&r)const{std::string o="uniform float irrcry_time;\nuniform vec2 irrcry_viewport_size;\n";for(const auto&u:r.uniforms){
    if(u.tierStatic&&options_.specializeTierStatic){auto it=options_.staticValues.find(u.name);const std::string value=it!=options_.staticValues.end()?it->second:u.defaultValue;if(!validStaticLiteral(value,u.type)){throw std::runtime_error("tier_static uniform '"+u.name+"' requires a scalar literal override or default");}o+="#define "+u.name+" "+value+"\n";}
    else o+="uniform "+u.type+" "+u.name+";\n";
}return o;}
std::string emitVertex(const Result&r){const bool legacy=target_==Target::LegacyGL21;std::string o=version()+"// Generated by IrrCry Editor .eshader compiler\n"+uniformDecls(r);o+=legacy?"attribute vec3 irrcry_position; varying vec2 irrcry_uv; varying vec4 irrcry_color; varying vec3 irrcry_normal_varying;\n":"in vec3 irrcry_position; out vec2 irrcry_uv; out vec4 irrcry_color; out vec3 irrcry_normal_varying;\n";o+="uniform mat4 irrcry_mvp; uniform mat4 irrcry_model;\nvec3 irrcry_vertex; vec3 irrcry_normal; vec3 irrcry_world_position; vec3 irrcry_world_position_offset=vec3(0.0);\nvoid main(){ irrcry_vertex=irrcry_position; irrcry_normal=vec3(0.0,0.0,1.0); irrcry_uv=vec2(0.0); irrcry_color=vec4(1.0); irrcry_world_position=(irrcry_model*vec4(irrcry_vertex,1.0)).xyz;\n";if(hasVertex_)o+=translate(vertexBody_,true,legacy)+"\n";o+="irrcry_normal_varying=irrcry_normal; gl_Position=irrcry_mvp*vec4(irrcry_vertex+irrcry_world_position_offset,1.0); }\n";return o;}
std::string emitFragment(const Result&r){const bool legacy=target_==Target::LegacyGL21;std::string o=version()+"// Generated by IrrCry Editor .eshader compiler\n"+uniformDecls(r);o+=legacy?"varying vec2 irrcry_uv; varying vec4 irrcry_color; varying vec3 irrcry_normal_varying;\n":"in vec2 irrcry_uv; in vec4 irrcry_color; in vec3 irrcry_normal_varying; out vec4 irrcry_frag_color;\n";o+="vec3 irrcry_albedo=vec3(1.0); float irrcry_metallic=0.0; float irrcry_specular=0.5; float irrcry_roughness=1.0; vec3 irrcry_emission=vec3(0.0); float irrcry_alpha=1.0; float irrcry_opacity_mask=1.0; float irrcry_ambient_occlusion=1.0; vec3 irrcry_normal_map=vec3(0.0,0.0,1.0); vec3 irrcry_view=vec3(0.0,0.0,1.0); vec2 irrcry_screen_uv=vec2(0.0);\nvoid main(){ irrcry_screen_uv=gl_FragCoord.xy/max(irrcry_viewport_size,vec2(1.0));\n";if(hasFragment_)o+=translate(fragmentBody_,false,legacy)+"\n";if(r.type==ShaderType::CanvasItem)o+=legacy?"gl_FragColor=vec4(irrcry_albedo,irrcry_alpha*irrcry_opacity_mask)*irrcry_color;\n":"irrcry_frag_color=vec4(irrcry_albedo,irrcry_alpha*irrcry_opacity_mask)*irrcry_color;\n";else o+=legacy?"gl_FragColor=vec4(irrcry_albedo*irrcry_ambient_occlusion+irrcry_emission,irrcry_alpha*irrcry_opacity_mask);\n":"irrcry_frag_color=vec4(irrcry_albedo*irrcry_ambient_occlusion+irrcry_emission,irrcry_alpha*irrcry_opacity_mask);\n";o+="}\n";return o;}
};
}
const char* targetName(Target target) noexcept {
    switch(target) {
        case Target::LegacyGL21: return "legacy_gl21";
        case Target::KeplerGL33: return "kepler_gl33";
        case Target::KeplerGL33Nvidia: return "nvidia_kepler_gl33";
    }
    return "kepler_gl33";
}
Result compile(std::string_view source,Target target){return Parser(source,target).run();}
Result compile(std::string_view source,Target target,const CompileOptions& options){return Parser(source,target,options).run();}
} // namespace irrcry::shader
