#include "graphics/vgeom/VisibilityBufferRenderer.h"
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
using namespace irrcry::graphics::vgeom;
using EGLDisplay=void*; using EGLConfig=void*; using EGLSurface=void*; using EGLContext=void*; using EGLint=int; using EGLBoolean=unsigned int; using EGLenum=unsigned int;
static void* eglLib{}; static void* glLib{}; using PFNEGLGETPROCADDRESS=void*(*)(const char*); static PFNEGLGETPROCADDRESS eglGetProcAddress{};
template<class T> T sym(const char* n){ auto p=dlsym(eglLib,n); if(!p){std::cerr<<"missing EGL symbol "<<n<<"\n";std::exit(2);} return reinterpret_cast<T>(p); }
template<class T> T gl(const char* n){ auto p=reinterpret_cast<void*>(eglGetProcAddress(n)); if(!p) p=dlsym(glLib,n); if(!p){std::cerr<<"missing GL symbol "<<n<<"\n";std::exit(3);} return reinterpret_cast<T>(p); }
using GLenum=unsigned int; using GLuint=unsigned int; using GLint=int; using GLsizei=int; using GLchar=char; using GLboolean=unsigned char; using GLbitfield=unsigned int; using GLfloat=float; using GLsizeiptr=ptrdiff_t;
#define GLFN(ret,name,args) using name##T=ret(*)args; static name##T name{};
GLFN(const unsigned char*, glGetString,(GLenum));
GLFN(GLuint, glCreateShader,(GLenum)); GLFN(void, glShaderSource,(GLuint,GLsizei,const GLchar* const*,const GLint*)); GLFN(void, glCompileShader,(GLuint)); GLFN(void, glGetShaderiv,(GLuint,GLenum,GLint*)); GLFN(void, glGetShaderInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*));
GLFN(GLuint, glCreateProgram,()); GLFN(void, glAttachShader,(GLuint,GLuint)); GLFN(void, glLinkProgram,(GLuint)); GLFN(void, glGetProgramiv,(GLuint,GLenum,GLint*)); GLFN(void, glGetProgramInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*));
GLFN(void, glGenTextures,(GLsizei,GLuint*)); GLFN(void, glBindTexture,(GLenum,GLuint)); GLFN(void, glTexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)); GLFN(void, glTexParameteri,(GLenum,GLenum,GLint));
GLFN(void, glGenFramebuffers,(GLsizei,GLuint*)); GLFN(void, glBindFramebuffer,(GLenum,GLuint)); GLFN(void, glFramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)); GLFN(void, glDrawBuffers,(GLsizei,const GLenum*)); GLFN(GLenum, glCheckFramebufferStatus,(GLenum));
GLFN(void, glGenBuffers,(GLsizei,GLuint*)); GLFN(void, glBindBuffer,(GLenum,GLuint)); GLFN(void, glBufferData,(GLenum,GLsizeiptr,const void*,GLenum)); GLFN(void, glBindBufferBase,(GLenum,GLuint,GLuint));
GLFN(void, glGenVertexArrays,(GLsizei,GLuint*)); GLFN(void, glBindVertexArray,(GLuint)); GLFN(void, glReadBuffer,(GLenum)); GLFN(void, glReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*)); GLFN(void, glFinish,()); GLFN(void, glDeleteProgram,(GLuint)); GLFN(void, glDeleteShader,(GLuint)); GLFN(void, glDeleteTextures,(GLsizei,const GLuint*)); GLFN(void, glDeleteFramebuffers,(GLsizei,const GLuint*)); GLFN(void, glDeleteBuffers,(GLsizei,const GLuint*)); GLFN(void, glDeleteVertexArrays,(GLsizei,const GLuint*));
static std::string readFile(const std::filesystem::path& p){std::ifstream f(p); if(!f) throw std::runtime_error("cannot open shader: "+p.string());return {std::istreambuf_iterator<char>(f),{}};}
static GLuint shader(GLenum type,const std::string& src){GLuint s=glCreateShader(type);const char* p=src.c_str();glShaderSource(s,1,&p,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,0x8B81,&ok);if(!ok){char log[8192]{};glGetShaderInfoLog(s,sizeof(log),nullptr,log);std::cerr<<log<<"\n";std::exit(4);}return s;}
static GLuint program(const std::vector<std::pair<GLenum,std::string>>& parts){GLuint p=glCreateProgram();std::vector<GLuint> shaders;for(auto& x:parts){auto s=shader(x.first,x.second);shaders.push_back(s);glAttachShader(p,s);}glLinkProgram(p);GLint ok=0;glGetProgramiv(p,0x8B82,&ok);if(!ok){char log[8192]{};glGetProgramInfoLog(p,sizeof(log),nullptr,log);std::cerr<<log<<"\n";std::exit(5);}for(auto s:shaders)glDeleteShader(s);return p;}
int main(){
 eglLib=dlopen("libEGL.so.1",RTLD_NOW|RTLD_GLOBAL); glLib=dlopen("libGL.so.1",RTLD_NOW|RTLD_GLOBAL); if(!eglLib){std::cerr<<"SKIP: libEGL missing\n";return 77;}
 eglGetProcAddress=sym<PFNEGLGETPROCADDRESS>("eglGetProcAddress");
 using GetPlatform=EGLDisplay(*)(EGLenum,void*,const EGLint*); auto getPlatform=reinterpret_cast<GetPlatform>(dlsym(eglLib,"eglGetPlatformDisplay")); if(!getPlatform)getPlatform=reinterpret_cast<GetPlatform>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
 auto eglInitialize=sym<EGLBoolean(*)(EGLDisplay,EGLint*,EGLint*)>("eglInitialize"); auto eglBindAPI=sym<EGLBoolean(*)(EGLenum)>("eglBindAPI"); auto eglChooseConfig=sym<EGLBoolean(*)(EGLDisplay,const EGLint*,EGLConfig*,EGLint,EGLint*)>("eglChooseConfig"); auto eglCreatePbufferSurface=sym<EGLSurface(*)(EGLDisplay,EGLConfig,const EGLint*)>("eglCreatePbufferSurface"); auto eglCreateContext=sym<EGLContext(*)(EGLDisplay,EGLConfig,EGLContext,const EGLint*)>("eglCreateContext"); auto eglMakeCurrent=sym<EGLBoolean(*)(EGLDisplay,EGLSurface,EGLSurface,EGLContext)>("eglMakeCurrent");
 if(!getPlatform){std::cerr<<"SKIP: surfaceless EGL unavailable\n";return 77;} EGLDisplay d=getPlatform(0x31DD,nullptr,nullptr); EGLint ma=0,mi=0;if(!eglInitialize(d,&ma,&mi)){std::cerr<<"SKIP: eglInitialize failed\n";return 77;} eglBindAPI(0x30A2);
 const EGLint ca[]={0x3033,1,0x3040,8,0x3024,8,0x3023,8,0x3022,8,0x3021,8,0x3038}; EGLConfig c{};EGLint nc=0;if(!eglChooseConfig(d,ca,&c,1,&nc)||!nc){std::cerr<<"SKIP: eglChooseConfig failed\n";return 77;}
 const EGLint pa[]={0x3057,64,0x3056,64,0x3038};auto surface=eglCreatePbufferSurface(d,c,pa); const EGLint xa[]={0x3098,4,0x30FB,3,0x30FD,1,0x3038};auto context=eglCreateContext(d,c,nullptr,xa);if(!context||!eglMakeCurrent(d,surface,surface,context)){std::cerr<<"SKIP: OpenGL 4.3 context unavailable\n";return 77;}
#define LOAD(n) n=gl<n##T>(#n)
 LOAD(glGetString);LOAD(glCreateShader);LOAD(glShaderSource);LOAD(glCompileShader);LOAD(glGetShaderiv);LOAD(glGetShaderInfoLog);LOAD(glCreateProgram);LOAD(glAttachShader);LOAD(glLinkProgram);LOAD(glGetProgramiv);LOAD(glGetProgramInfoLog);LOAD(glDeleteShader);LOAD(glGenTextures);LOAD(glBindTexture);LOAD(glTexImage2D);LOAD(glTexParameteri);LOAD(glGenFramebuffers);LOAD(glBindFramebuffer);LOAD(glFramebufferTexture2D);LOAD(glDrawBuffers);LOAD(glCheckFramebufferStatus);LOAD(glGenBuffers);LOAD(glBindBuffer);LOAD(glBufferData);LOAD(glBindBufferBase);LOAD(glGenVertexArrays);LOAD(glBindVertexArray);LOAD(glReadBuffer);LOAD(glReadPixels);LOAD(glFinish);LOAD(glDeleteProgram);LOAD(glDeleteTextures);LOAD(glDeleteFramebuffers);LOAD(glDeleteBuffers);LOAD(glDeleteVertexArrays);
#undef LOAD
 std::cout<<(const char*)glGetString(0x1F02)<<"\n";
 const auto shaderRoot=std::filesystem::path(IRCRY_SOURCE_DIR)/"assets/shaders/rev9";
 auto cull=program({{0x91B9,readFile(shaderRoot/"vgeom_cluster_cull.comp")}});
 auto vis=program({{0x8B31,readFile(shaderRoot/"visibility_buffer.vert")},{0x8B30,readFile(shaderRoot/"visibility_buffer.frag")}});
 auto resolve=program({{0x8B31,readFile(shaderRoot/"temporal_upscale.vert")},{0x8B30,readFile(shaderRoot/"visibility_resolve.frag")}});
 auto makeTex=[](GLint internal,GLenum format,GLenum type){GLuint t{};glGenTextures(1,&t);glBindTexture(0x0DE1,t);glTexImage2D(0x0DE1,0,internal,64,64,0,format,type,nullptr);glTexParameteri(0x0DE1,0x2801,0x2600);glTexParameteri(0x0DE1,0x2800,0x2600);glTexParameteri(0x0DE1,0x2802,0x812F);glTexParameteri(0x0DE1,0x2803,0x812F);return t;};
 GLuint id=makeTex(0x8D70,0x8D99,0x1405); // RGBA32UI / RGBA_INTEGER
 GLuint aux=makeTex(0x881A,0x1908,0x140B); // RGBA16F
 GLuint depth=makeTex(0x81A6,0x1902,0x1405); // DEPTH_COMPONENT24
 GLuint out=makeTex(0x8058,0x1908,0x1401); // RGBA8
 GLuint visFbo{},outFbo{};glGenFramebuffers(1,&visFbo);glBindFramebuffer(0x8D40,visFbo);glFramebufferTexture2D(0x8D40,0x8CE0,0x0DE1,id,0);glFramebufferTexture2D(0x8D40,0x8CE1,0x0DE1,aux,0);glFramebufferTexture2D(0x8D40,0x8D00,0x0DE1,depth,0);GLenum db[]={0x8CE0,0x8CE1};glDrawBuffers(2,db);if(glCheckFramebufferStatus(0x8D40)!=0x8CD5){std::cerr<<"visibility FBO incomplete\n";return 20;}
 glGenFramebuffers(1,&outFbo);glBindFramebuffer(0x8D40,outFbo);glFramebufferTexture2D(0x8D40,0x8CE0,0x0DE1,out,0);GLenum ob[]={0x8CE0};glDrawBuffers(1,ob);if(glCheckFramebufferStatus(0x8D40)!=0x8CD5){std::cerr<<"output FBO incomplete\n";return 21;}
 GLuint atlas=makeTex(0x8058,0x1908,0x1401);unsigned char white[4]={255,255,255,255};glBindTexture(0x0DE1,atlas);glTexImage2D(0x0DE1,0,0x8058,1,1,0,0x1908,0x1401,white);
 struct Mat{float base[4];float emissive[4];float rect[4];} material{{1,0,0,1},{0,0,0,1},{0,0,1,1}};GLuint materialBuffer{};glGenBuffers(1,&materialBuffer);glBindBuffer(0x90D2,materialBuffer);glBufferData(0x90D2,sizeof(material),&material,0x88E4);glBindBufferBase(0x90D2,4,materialBuffer);
 GLuint fullscreen{};glGenVertexArrays(1,&fullscreen);glBindVertexArray(fullscreen);
 OpenGL43Functions funcs;std::string error;auto resolver=[](const char* n)->GlGenericProc{return reinterpret_cast<GlGenericProc>(eglGetProcAddress(n));};if(!loadOpenGL43Functions(resolver,funcs,&error)){std::cerr<<error<<"\n";return 22;}
 OpenGL43VisibilityBufferRenderer renderer;VisibilityTargets targets{visFbo,outFbo,id,aux,atlas,0,materialBuffer,fullscreen,1};if(!renderer.initialize(funcs,{cull,vis,resolve},targets,&error)){std::cerr<<"init: "<<error<<"\n";return 23;}
 VisibilityScene scene;scene.vertices.resize(3);float ps[3][3]={{-0.8f,-0.8f,0},{0.8f,-0.8f,0},{0,0.8f,0}};for(int i=0;i<3;i++){for(int k=0;k<3;k++)scene.vertices[i].position[k]=ps[i][k];scene.vertices[i].normal[2]=1;scene.vertices[i].uv[0]=i==1?1.0f:0.0f;scene.vertices[i].uv[1]=i==2?1.0f:0.0f;}scene.indices={0,1,2};GpuClusterRecord cluster{};cluster.sphere[3]=1.2f;cluster.cone[2]=1;cluster.cone[3]=-1;cluster.geometry[1]=3;cluster.geometry[3]=3;cluster.metadata[0]=0;scene.clusters.push_back(cluster);GpuInstanceRecord inst{};for(int i=0;i<4;i++){inst.world[i*5]=1;inst.normal[i*5]=1;}scene.instances.push_back(inst);scene.candidates.push_back({0,0,0,0});if(!renderer.uploadScene(scene,&error)){std::cerr<<"upload: "<<error<<"\n";return 24;}
 VisibilityFrame frame;frame.width=64;frame.height=64;frame.viewProjection[0]=frame.viewProjection[5]=frame.viewProjection[10]=frame.viewProjection[15]=1;frame.cameraPosition={0,0,2};frame.pixelScale=900;frame.minimumFeaturePixels=0.1f;frame.lightDirection={0,0,1};float planes[6][4]={{1,0,0,1},{-1,0,0,1},{0,1,0,1},{0,-1,0,1},{0,0,1,1},{0,0,-1,1}};for(int i=0;i<6;i++)for(int j=0;j<4;j++)frame.frustumPlanes[i*4+j]=planes[i][j];VisibilityFrameStats stats;if(!renderer.renderFrame(frame,&stats,&error)){std::cerr<<"render: "<<error<<"\n";return 25;}glFinish();glBindFramebuffer(0x8D40,outFbo);glReadBuffer(0x8CE0);unsigned char px[4]{};glReadPixels(32,32,1,1,0x1908,0x1401,px);std::cout<<"center pixel rgba="<<(int)px[0]<<","<<(int)px[1]<<","<<(int)px[2]<<","<<(int)px[3]<<" dispatch="<<stats.candidatesDispatched<<"\n";
 renderer.shutdown();glDeleteProgram(cull);glDeleteProgram(vis);glDeleteProgram(resolve);GLuint deadTextures[5]={id,aux,depth,out,atlas};glDeleteTextures(5,deadTextures);glDeleteFramebuffers(1,&visFbo);glDeleteFramebuffers(1,&outFbo);glDeleteBuffers(1,&materialBuffer);glDeleteVertexArrays(1,&fullscreen);
 if(px[0]<=180||px[1]>=40||px[2]>=40||!stats.usedGpuCulling||!stats.ranResolve){std::cerr<<"GPU visibility integration pixel assertion failed\n";return 26;} std::cout<<"GPU visibility integration passed\n";return 0;
}
