#include "material/MaterialGraph.h"
#include "core/Json.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <functional>
#include <set>
#include <sstream>
#include <fstream>
#include <map>
#include <unordered_map>
namespace irrcry::material { namespace {
std::string number(float v){std::ostringstream s;s.precision(8);s<<v;return s.str();}
}
bool Graph::addNode(Node n){if(n.id==0||find(n.id))return false;nodes.push_back(std::move(n));return true;}
bool Graph::connect(Link l,std::string*e){if(!find(l.from)||!find(l.to)||l.from==l.to||l.input.empty()){if(e)*e="invalid material link";return false;}auto i=std::find_if(links.begin(),links.end(),[&](const Link&x){return x.to==l.to&&x.input==l.input;});if(i==links.end())links.push_back(std::move(l));else *i=std::move(l);return true;}
const Node* Graph::find(std::uint32_t id)const noexcept{auto i=std::find_if(nodes.begin(),nodes.end(),[&](const Node&n){return n.id==id;});return i==nodes.end()?nullptr:&*i;}

namespace {
const char* nodeName(NodeKind k){
    static const char* names[]={"Scalar","Vector3","Vector4","Parameter","TextureSample2D","Add","Subtract","Multiply","Lerp","Clamp","Dot","Normalize","Fresnel","Time","UV","StaticSwitchParameter","Output","Absolute","OneMinus","Sine","Cosine","Power","Minimum","Maximum","Saturate","SmoothStep","MultiplyAdd","Cross","Length","Distance","Reflect","Refract","Step","ArcSine","ArcCosine","ArcTangent","Tangent","Atan2","Exponential","Logarithm","Log2","SquareRoot","Floor","Ceiling","Fraction","Modulo","Negate","Compare","VectorRotate","VectorScale","VectorClamp","TextureChecker","TextureGradient","TextureWave","TextureCellHash","TextureCellDistance"};
    const auto index=static_cast<unsigned>(k);
    return index < (sizeof(names)/sizeof(names[0])) ? names[index] : "Unknown";
}
bool nodeKindFrom(const std::string&s,NodeKind&k){for(unsigned i=0;i<=static_cast<unsigned>(NodeKind::TextureCellDistance);++i)if(s==nodeName(static_cast<NodeKind>(i))){k=static_cast<NodeKind>(i);return true;}return false;}
}
std::string serializeGraphJson(const Graph&g){using core::json::Value;Value root(Value::Object{});root["schemaVersion"]=1;root["outputNode"]=static_cast<int>(g.outputNode);root["shaderType"]=static_cast<int>(g.shaderType);root["blendMode"]=static_cast<int>(g.blendMode);root["shadingModel"]=static_cast<int>(g.shadingModel);root["doubleSided"]=g.doubleSided;Value::Array ns;for(const auto&n:g.nodes){Value x(Value::Object{});x["id"]=static_cast<int>(n.id);x["kind"]=nodeName(n.kind);x["name"]=n.name;x["parameterName"]=n.parameterName;x["valueType"]=n.type.name;x["texturePath"]=n.texturePath;Value::Array values;for(float v:n.value)values.emplace_back(v);x["value"]=std::move(values);ns.push_back(std::move(x));}root["nodes"]=std::move(ns);Value::Array ls;for(const auto&l:g.links){Value x(Value::Object{});x["from"]=static_cast<int>(l.from);x["to"]=static_cast<int>(l.to);x["input"]=l.input;ls.push_back(std::move(x));}root["links"]=std::move(ls);return core::json::dump(root,2);}
bool parseGraphJson(std::string_view text,Graph&out,std::string*error){try{using namespace core::json;auto root=Parser(text).parse();if(!root.isObject())throw std::runtime_error("material root must be object");std::uint32_t version{};if(!asUInt(root.get("schemaVersion"),version)||version!=1)throw std::runtime_error("unsupported material graph schemaVersion");auto integer=[](const Value*v,int def=0){return v&&v->isNumber()&&std::floor(v->number())==v->number()?static_cast<int>(v->number()):def;};auto string=[&](const Value*v,const char*what){std::string s;if(!asString(v,s))throw std::runtime_error(std::string("missing ")+what);return s;};Graph g;g.outputNode=static_cast<std::uint32_t>(integer(root.get("outputNode")));g.shaderType=static_cast<shader::ShaderType>(std::clamp(integer(root.get("shaderType")),0,static_cast<int>(shader::ShaderType::Particles)));g.blendMode=static_cast<BlendMode>(std::clamp(integer(root.get("blendMode")),0,static_cast<int>(BlendMode::Additive)));g.shadingModel=static_cast<ShadingModel>(std::clamp(integer(root.get("shadingModel")),0,static_cast<int>(ShadingModel::FoliageSubsurface)));if(auto v=root.get("doubleSided")){if(!v->isBool())throw std::runtime_error("doubleSided must be boolean");g.doubleSided=v->boolean();}auto nodes=root.get("nodes");if(!nodes||!nodes->isArray()||nodes->array().size()>10000)throw std::runtime_error("nodes must be an array");for(const auto&v:nodes->array()){Node n;n.id=static_cast<std::uint32_t>(integer(v.get("id")));NodeKind k;if(!nodeKindFrom(string(v.get("kind"),"node kind"),k))throw std::runtime_error("unknown material node kind");n.kind=k;asString(v.get("name"),n.name);asString(v.get("parameterName"),n.parameterName);asString(v.get("valueType"),n.type.name);asString(v.get("texturePath"),n.texturePath);if(auto values=v.get("value")){if(!values->isArray()||values->array().size()>16)throw std::runtime_error("node value must be an array of at most 16 numbers");n.value.clear();for(const auto&x:values->array()){if(!x.isNumber()||!std::isfinite(x.number()))throw std::runtime_error("invalid node value");n.value.push_back(static_cast<float>(x.number()));}}if(!g.addNode(std::move(n)))throw std::runtime_error("duplicate or invalid material node id");}auto links=root.get("links");if(links){if(!links->isArray()||links->array().size()>50000)throw std::runtime_error("links must be an array");for(const auto&v:links->array()){Link l;l.from=static_cast<std::uint32_t>(integer(v.get("from")));l.to=static_cast<std::uint32_t>(integer(v.get("to")));l.input=string(v.get("input"),"link input");std::string e;if(!g.connect(std::move(l),&e))throw std::runtime_error(e);}}if(!g.find(g.outputNode)||g.find(g.outputNode)->kind!=NodeKind::Output)throw std::runtime_error("outputNode must identify an Output node");out=std::move(g);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool loadGraphJson(const std::filesystem::path&p,Graph&g,std::string*error){try{std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open material graph");std::string data((std::istreambuf_iterator<char>(f)),{});return parseGraphJson(data,g,error);}catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool saveGraphJson(const std::filesystem::path&p,const Graph&g,std::string*error){try{auto tmp=p;tmp+=".tmp";if(!p.parent_path().empty())std::filesystem::create_directories(p.parent_path());auto data=serializeGraphJson(g);{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create material graph");f.write(data.data(),static_cast<std::streamsize>(data.size()));f.flush();if(!f)throw std::runtime_error("material graph write failed");}std::error_code ec;std::filesystem::rename(tmp,p,ec);if(ec){std::filesystem::remove(tmp);throw std::runtime_error(ec.message());}return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}

CompiledMaterial Compiler::compile(const Graph&g,shader::Target target)const{CompiledMaterial r;const Node*out=g.find(g.outputNode);if(!out||out->kind!=NodeKind::Output){r.diagnostics.emplace_back("material graph requires an Output node");return r;}std::unordered_map<std::string,std::uint32_t>inputs;for(const auto&l:g.links)if(l.to==out->id)inputs[l.input]=l.from;std::unordered_map<std::uint32_t,std::string>cache;std::set<std::uint32_t>active;
 std::function<std::string(std::uint32_t)>expr=[&](std::uint32_t id)->std::string{if(auto i=cache.find(id);i!=cache.end())return i->second;if(!active.insert(id).second)throw std::runtime_error("material graph contains a cycle");const Node*n=g.find(id);if(!n)throw std::runtime_error("material link references missing node");auto input=[&](const char*name,const std::string&fallback){auto it=std::find_if(g.links.begin(),g.links.end(),[&](const Link&l){return l.to==id&&l.input==name;});return it==g.links.end()?fallback:expr(it->from);};std::string v;switch(n->kind){case NodeKind::Scalar:v=n->value.empty()?"0.0":number(n->value[0]);break;case NodeKind::Vector3:v="vec3("+number(n->value.size()>0?n->value[0]:0)+","+number(n->value.size()>1?n->value[1]:0)+","+number(n->value.size()>2?n->value[2]:0)+")";break;case NodeKind::Vector4:v="vec4("+number(n->value.size()>0?n->value[0]:0)+","+number(n->value.size()>1?n->value[1]:0)+","+number(n->value.size()>2?n->value[2]:0)+","+number(n->value.size()>3?n->value[3]:1)+")";break;case NodeKind::Parameter:{Parameter p{n->parameterName,n->type.name,n->value,n->texturePath};if(p.name.empty())throw std::runtime_error("Parameter node has no parameterName");r.parameters.push_back(p);v=p.name;break;}case NodeKind::TextureSample2D:{Parameter p{n->parameterName.empty()?n->name:n->parameterName,"sampler2D",{},n->texturePath};if(p.name.empty())p.name="albedo_tex";r.parameters.push_back(p);v="texture("+p.name+","+input("uv","UV")+")";break;}case NodeKind::Add:v="("+input("a","0.0")+" + "+input("b","0.0")+")";break;case NodeKind::Subtract:v="("+input("a","0.0")+" - "+input("b","0.0")+")";break;case NodeKind::Multiply:v="("+input("a","1.0")+" * "+input("b","1.0")+")";break;case NodeKind::Lerp:v="mix("+input("a","0.0")+","+input("b","1.0")+","+input("t","0.5")+")";break;case NodeKind::Clamp:v="clamp("+input("value","0.0")+","+input("min","0.0")+","+input("max","1.0")+")";break;case NodeKind::Dot:v="dot("+input("a","vec3(0.0)")+","+input("b","vec3(0.0)")+")";break;case NodeKind::Normalize:v="normalize("+input("value","vec3(0.0,0.0,1.0)")+")";break;case NodeKind::Fresnel:v="pow(1.0-max(dot(normalize(NORMAL),normalize(VIEW)),0.0),"+input("power","5.0")+")";break;case NodeKind::Time:v="TIME";break;case NodeKind::UV:v="UV";break;case NodeKind::StaticSwitchParameter:{const auto choose=input("condition",n->value.empty()?"0.0":(n->value[0]>=0.5f?"1.0":"0.0"));v="("+choose+" >= 0.5 ? "+input("true","1.0")+" : "+input("false","0.0")+")";break;}
 case NodeKind::Absolute:v="abs("+input("value","0.0")+")";break;
 case NodeKind::OneMinus:v="(1.0 - "+input("value","0.0")+")";break;
 case NodeKind::Sine:v="sin("+input("value","0.0")+")";break;
 case NodeKind::Cosine:v="cos("+input("value","0.0")+")";break;
 case NodeKind::Power:v="pow("+input("base","1.0")+","+input("exponent","1.0")+")";break;
 case NodeKind::Minimum:v="min("+input("a","0.0")+","+input("b","0.0")+")";break;
 case NodeKind::Maximum:v="max("+input("a","0.0")+","+input("b","0.0")+")";break;
 case NodeKind::Saturate:v="clamp("+input("value","0.0")+",0.0,1.0)";break;
 case NodeKind::SmoothStep:v="smoothstep("+input("edge0","0.0")+","+input("edge1","1.0")+","+input("value","0.5")+")";break;
 case NodeKind::MultiplyAdd:v="("+input("a","0.0")+" * "+input("b","1.0")+" + "+input("c","0.0")+")";break;
 case NodeKind::Cross:v="cross("+input("a","vec3(1.0,0.0,0.0)")+","+input("b","vec3(0.0,1.0,0.0)")+")";break;
 case NodeKind::Length:v="length("+input("value","vec3(0.0)")+")";break;
 case NodeKind::Distance:v="distance("+input("a","vec3(0.0)")+","+input("b","vec3(1.0)")+")";break;
 case NodeKind::Reflect:v="reflect("+input("incident","vec3(0.0,0.0,-1.0)")+","+input("normal","vec3(0.0,0.0,1.0)")+")";break;
 case NodeKind::Refract:v="refract("+input("incident","vec3(0.0,0.0,-1.0)")+","+input("normal","vec3(0.0,0.0,1.0)")+","+input("eta","1.0")+")";break;
 case NodeKind::Step:v="step("+input("edge","0.5")+","+input("value","0.0")+")";break;
 case NodeKind::ArcSine:v="asin("+input("value","0.0")+")";break;
 case NodeKind::ArcCosine:v="acos("+input("value","1.0")+")";break;
 case NodeKind::ArcTangent:v="atan("+input("value","0.0")+")";break;
 case NodeKind::Tangent:v="tan("+input("value","0.0")+")";break;
 case NodeKind::Atan2:v="atan("+input("y","0.0")+","+input("x","1.0")+")";break;
 case NodeKind::Exponential:v="exp("+input("value","0.0")+")";break;
 case NodeKind::Logarithm:v="log("+input("value","1.0")+")";break;
 case NodeKind::Log2:v="(log("+input("value","1.0")+") / log(2.0))";break;
 case NodeKind::SquareRoot:v="sqrt(max("+input("value","0.0")+",0.0))";break;
 case NodeKind::Floor:v="floor("+input("value","0.0")+")";break;
 case NodeKind::Ceiling:v="ceil("+input("value","0.0")+")";break;
 case NodeKind::Fraction:v="fract("+input("value","0.0")+")";break;
 case NodeKind::Modulo:v="mod("+input("a","0.0")+","+input("b","1.0")+")";break;
 case NodeKind::Negate:v="(-"+input("value","0.0")+")";break;
 case NodeKind::Compare:v="(abs("+input("a","0.0")+" - "+input("b","0.0")+") <= "+input("epsilon","0.0001")+" ? 1.0 : 0.0)";break;
 case NodeKind::VectorRotate:v="(cos("+input("angle","0.0")+") * "+input("vector","vec3(1.0,0.0,0.0)")+" + sin("+input("angle","0.0")+") * cross(normalize("+input("axis","vec3(0.0,0.0,1.0)")+"),"+input("vector","vec3(1.0,0.0,0.0)")+"))";break;
 case NodeKind::VectorScale:v="("+input("vector","vec3(0.0)")+" * "+input("scale","1.0")+")";break;
 case NodeKind::VectorClamp:v="clamp("+input("vector","vec3(0.0)")+","+input("min","vec3(0.0)")+","+input("max","vec3(1.0)")+")";break;
 case NodeKind::TextureChecker:{const auto uv=input("uv","UV"),scale=input("scale","8.0");const auto checker="mod(floor(("+uv+").x * "+scale+") + floor(("+uv+").y * "+scale+"), 2.0)";v="mix("+input("colorA","vec3(0.025)")+","+input("colorB","vec3(0.85)")+","+checker+")";break;}
 case NodeKind::TextureGradient:{const auto uv=input("uv","UV");v="mix("+input("colorA","vec3(0.0)")+","+input("colorB","vec3(1.0)")+",clamp(("+uv+").x * "+input("scale","1.0")+",0.0,1.0))";break;}
 case NodeKind::TextureWave:{const auto uv=input("uv","UV");const auto wave="(0.5 + 0.5 * sin(("+uv+").x * "+input("scale","12.56637")+" + ("+uv+").y * "+input("secondaryScale","0.0")+"))";v="mix("+input("colorA","vec3(0.0)")+","+input("colorB","vec3(1.0)")+","+wave+")";break;}
 case NodeKind::TextureCellHash:{const auto uv=input("uv","UV");v="vec3(fract(sin(dot(floor(("+uv+") * "+input("scale","16.0")+"), vec2(127.1, 311.7))) * 43758.5453))";break;}
 case NodeKind::TextureCellDistance:{const auto uv=input("uv","UV");const auto local="(fract(("+uv+") * "+input("scale","8.0")+") - vec2(0.5))";v="vec3(1.0 - smoothstep("+input("innerRadius","0.15")+", "+input("outerRadius","0.48")+", length("+local+")))";break;}
 case NodeKind::Output:throw std::runtime_error("Output node cannot be used as an expression");}active.erase(id);cache[id]=v;return v;};
 try{std::ostringstream src;src<<"shader_type "<<(g.shaderType==shader::ShaderType::CanvasItem?"canvas_item":g.shaderType==shader::ShaderType::Particles?"particles":"spatial")<<";\n";
 std::vector<std::string> renderModes;
 if(g.blendMode==BlendMode::Additive) renderModes.emplace_back("blend_add");
 else if(g.blendMode==BlendMode::Translucent||g.blendMode==BlendMode::Masked) renderModes.emplace_back("blend_mix");
 if(g.shadingModel==ShadingModel::Unlit) renderModes.emplace_back("unshaded");
 if(g.doubleSided) renderModes.emplace_back("cull_disabled");
 if(!renderModes.empty()){src<<"render_mode ";for(std::size_t i=0;i<renderModes.size();++i){if(i)src<<", ";src<<renderModes[i];}src<<";\n";}
 std::set<std::string>declared;for(const auto&p:r.parameters)if(declared.insert(p.name).second){if(p.type=="sampler2D")src<<"uniform sampler2D "<<p.name<<";\n";else if(p.type=="vec3"||p.type=="vec4"||p.type=="float"||p.type=="int")src<<"uniform "<<p.type<<" "<<p.name<<";\n";else throw std::runtime_error("unsupported material parameter type: "+p.type);}src<<"void fragment() {\n";const std::array<std::pair<const char*,const char*>,10>outs{{{"BaseColor","ALBEDO"},{"Metallic","METALLIC"},{"Specular","SPECULAR"},{"Roughness","ROUGHNESS"},{"Emissive","EMISSION"},{"Opacity","ALPHA"},{"OpacityMask","OPACITY_MASK"},{"AmbientOcclusion","AMBIENT_OCCLUSION"},{"Normal","NORMAL_MAP"},{"WorldPositionOffset","WORLD_POSITION_OFFSET"}}};
 bool hasWpo=false;
 for(auto [inputName,dest]:outs){auto it=inputs.find(inputName);if(it!=inputs.end()){auto value=expr(it->second);if(std::string_view(inputName)=="BaseColor"&&value.starts_with("texture("))value+=".rgb";if(std::string_view(inputName)=="WorldPositionOffset"){hasWpo=true;continue;}src<<dest<<" = "<<value<<";\n";}}
 src<<"}\n";if(hasWpo){src<<"void vertex() {\nWORLD_POSITION_OFFSET = "<<expr(inputs.at("WorldPositionOffset"))<<";\n}\n";}r.shader=shader::compile(src.str(),target);if(!r.shader.success)r.diagnostics.push_back("shader "+std::to_string(r.shader.diagnostic.line)+":"+std::to_string(r.shader.diagnostic.column)+": "+r.shader.diagnostic.message);else{std::string combined=r.shader.vertexSource+r.shader.fragmentSource;r.cacheKey=assetfmt::hash64({reinterpret_cast<const std::byte*>(combined.data()),combined.size()});}}catch(const std::exception&e){r.diagnostics.push_back(e.what());}return r;}
bool Compiler::compileToCache(const Graph&g,shader::Target t,const std::filesystem::path&p,CompiledMaterial*result,std::string*error)const{auto c=compile(g,t);if(!c.shader.success){if(error)*error=c.diagnostics.empty()?"material compilation failed":c.diagnostics.front();if(result)*result=std::move(c);return false;}assetfmt::Asset a;a.type=assetfmt::AssetType::ShaderCache;a.guid=assetfmt::Guid("material-cache-"+std::to_string(c.cacheKey));assetfmt::Chunk v;v.id=assetfmt::ChunkShader;std::string data=c.shader.vertexSource+"\n/* FRAGMENT */\n"+c.shader.fragmentSource;v.bytes.resize(data.size());std::memcpy(v.bytes.data(),data.data(),data.size());a.chunks.push_back(std::move(v));assetfmt::Chunk meta;meta.id=assetfmt::ChunkMeta;std::string m="key="+std::to_string(c.cacheKey)+"\ntarget="+shader::targetName(t);if(t==shader::Target::KeplerGL33Nvidia)m+="\ndriver_compile=async_shared_context\nprogram_binary=GL_ARB_get_program_binary_if_supported\nworker_count=1\nprogram_registry=deduplicated\n";meta.bytes.resize(m.size());std::memcpy(meta.bytes.data(),m.data(),m.size());a.chunks.push_back(std::move(meta));if(!assetfmt::writeEAsset(p,a,error))return false;if(result)*result=std::move(c);return true;}

std::string serializeInstanceJson(const Instance& instance) {
    using core::json::Value;
    Value root(Value::Object{});
    root["schemaVersion"] = 1;
    root["parentGuid"] = instance.parent.toString();
    Value::Array overrides;
    for (const auto& [name, parameter] : instance.overrides) {
        Value item(Value::Object{});
        item["name"] = name;
        item["type"] = parameter.type;
        item["texture"] = parameter.texture;
        Value::Array values;
        for (const auto value : parameter.value) values.emplace_back(value);
        item["value"] = std::move(values);
        overrides.push_back(std::move(item));
    }
    root["overrides"] = std::move(overrides);
    return core::json::dump(root, 2);
}

bool parseInstanceJson(std::string_view source, Instance& out, std::string* error) {
    try {
        using namespace core::json;
        const auto root = Parser(source).parse();
        if (!root.isObject()) throw std::runtime_error("material instance root must be an object");
        std::uint32_t version{};
        if (!asUInt(root.get("schemaVersion"), version) || version != 1)
            throw std::runtime_error("unsupported material instance schemaVersion");
        Instance parsed;
        std::string parent;
        if (!asString(root.get("parentGuid"), parent) || !assetfmt::Guid::parseUuid(parent, parsed.parent))
            throw std::runtime_error("material instance requires a valid parentGuid");
        const auto* list = root.get("overrides");
        if (!list || !list->isArray() || list->array().size() > 4096)
            throw std::runtime_error("overrides must be an array with at most 4096 entries");
        for (const auto& item : list->array()) {
            if (!item.isObject()) throw std::runtime_error("material override must be an object");
            Parameter parameter;
            if (!asString(item.get("name"), parameter.name) || parameter.name.empty() ||
                !asString(item.get("type"), parameter.type))
                throw std::runtime_error("material override requires name and type");
            asString(item.get("texture"), parameter.texture);
            const auto* values = item.get("value");
            if (values) {
                if (!values->isArray() || values->array().size() > 16)
                    throw std::runtime_error("material override value must be an array with at most 16 numbers");
                for (const auto& value : values->array()) {
                    if (!value.isNumber() || !std::isfinite(value.number()))
                        throw std::runtime_error("material override contains a non-finite value");
                    parameter.value.push_back(static_cast<float>(value.number()));
                }
            }
            if (parameter.type != "float" && parameter.type != "int" && parameter.type != "vec3" &&
                parameter.type != "vec4" && parameter.type != "sampler2D")
                throw std::runtime_error("unsupported material override type: " + parameter.type);
            if (parameter.type == "sampler2D" && parameter.texture.empty())
                throw std::runtime_error("sampler2D material override requires a texture path");
            if (parameter.type == "float" && parameter.value.size() != 1)
                throw std::runtime_error("float material override requires one value");
            if (parameter.type == "int" && parameter.value.size() != 1)
                throw std::runtime_error("int material override requires one value");
            if (parameter.type == "vec3" && parameter.value.size() != 3)
                throw std::runtime_error("vec3 material override requires three values");
            if (parameter.type == "vec4" && parameter.value.size() != 4)
                throw std::runtime_error("vec4 material override requires four values");
            if (!parsed.overrides.emplace(parameter.name, std::move(parameter)).second)
                throw std::runtime_error("duplicate material override name");
        }
        out = std::move(parsed);
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

bool saveInstanceAsset(const std::filesystem::path& path, assetfmt::Guid guid,
                       const Instance& instance, std::string* error) {
    if (guid.isZero() || instance.parent.isZero()) {
        if (error) *error = "material instance and parent GUIDs must not be zero";
        return false;
    }
    assetfmt::Asset asset;
    asset.type = assetfmt::AssetType::MaterialInstance;
    asset.guid = guid;
    asset.dependencies.push_back(instance.parent);
    assetfmt::Chunk data;
    data.id = assetfmt::ChunkData;
    const auto json = serializeInstanceJson(instance);
    data.bytes.resize(json.size());
    std::memcpy(data.bytes.data(), json.data(), json.size());
    asset.chunks.push_back(std::move(data));
    return assetfmt::writeEAsset(path, asset, error);
}

bool loadInstanceAsset(const std::filesystem::path& path, Instance& out,
                       assetfmt::Guid* assetGuid, std::string* error) {
    assetfmt::Asset asset;
    if (!assetfmt::readEAsset(path, asset, error)) return false;
    if (asset.type != assetfmt::AssetType::MaterialInstance || asset.chunks.empty()) {
        if (error) *error = "file is not a MaterialInstance EAsset";
        return false;
    }
    const auto data = std::find_if(asset.chunks.begin(), asset.chunks.end(), [](const auto& chunk) {
        return chunk.id == assetfmt::ChunkData;
    });
    if (data == asset.chunks.end()) {
        if (error) *error = "material instance DATA chunk is missing";
        return false;
    }
    const std::string json(reinterpret_cast<const char*>(data->bytes.data()), data->bytes.size());
    Instance parsed;
    if (!parseInstanceJson(json, parsed, error)) return false;
    if (std::find(asset.dependencies.begin(), asset.dependencies.end(), parsed.parent) == asset.dependencies.end()) {
        if (error) *error = "material instance parent GUID is not declared as an EAsset dependency";
        return false;
    }
    if (assetGuid) *assetGuid = asset.guid;
    out = std::move(parsed);
    return true;
}

void MaterialBinding::setBase(CompiledMaterial v){base_=std::move(v);active_=base_;values_.clear();for(const auto&p:base_.parameters)values_.insert_or_assign(p.name,p);}
bool MaterialBinding::apply(const Instance&i,std::string*error){values_.clear();for(const auto&p:base_.parameters)values_.insert_or_assign(p.name,p);for(const auto&[name,value]:i.overrides){auto it=values_.find(name);if(it==values_.end()){if(error)*error="unknown material parameter: "+name;return false;}if(it->second.type!=value.type){if(error)*error="material parameter type mismatch: "+name;return false;}it->second=value;}active_=base_;return true;}
} // namespace irrcry::material
