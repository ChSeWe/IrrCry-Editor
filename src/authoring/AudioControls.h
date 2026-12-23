#pragma once
#include "core/Types.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::authoring::ace {
enum class Middleware : std::uint8_t { SDL, Wwise, FMOD, ADX2 };
enum class ControlType : std::uint8_t { Trigger, Parameter, Switch, State, Environment, Preload, Vca, Snapshot };
struct Control final { std::uint64_t id{}; ControlType type{ControlType::Trigger}; std::string name; std::string description; std::string localizedName; std::string connection; float minimum{}; float maximum{1}; float defaultValue{}; bool readOnly{false}; Middleware middleware{Middleware::SDL}; };
struct Preload final { std::string name; std::string scope{"global"}; std::vector<std::string> triggers; bool autoLoad{false}; Middleware middleware{Middleware::SDL}; };
struct MiddlewareFile final { Middleware middleware{Middleware::SDL}; std::string relativePath; };
struct Validation final { std::vector<std::string> errors; std::vector<std::string> warnings; [[nodiscard]] bool ok()const noexcept{return errors.empty();} };
class Project final {
public: std::string name; std::vector<Control> controls; std::vector<Preload> preloads; std::vector<MiddlewareFile> middlewareFiles; bool dirty{false};
    bool upsert(Control control); bool remove(std::uint64_t id); bool addPreload(Preload preload);
    [[nodiscard]] const Control* find(std::uint64_t id)const noexcept;
    [[nodiscard]] Validation validate()const;
    [[nodiscard]] std::string serialize(Middleware middleware)const;
    bool deserialize(std::string_view json,std::string* error=nullptr);
    [[nodiscard]] std::vector<Control> filter(ControlType type,std::string_view query={})const;
};
class IBackend {
public: virtual ~IBackend()=default; virtual std::string name()const=0;
    virtual bool trigger(std::string_view name,float gain)=0; virtual void stop(std::string_view name)=0;
    virtual bool setParameter(std::string_view name,float value)=0;
    virtual bool setSwitch(std::string_view name,std::string_view value)=0;
    virtual bool setState(std::string_view group,std::string_view value)=0;
    virtual bool setEnvironment(std::string_view name,float amount)=0;
    virtual bool preload(std::string_view name)=0; virtual void unload(std::string_view name)=0;
    virtual void pauseAll(bool paused)=0;
};
/** Adapter-free preview backend; preserves control calls for UI/tests but plays no sound. */
class NullBackend final:public IBackend {
public: std::string name()const override{return "Null (no audio device)";} bool trigger(std::string_view,float)override; void stop(std::string_view)override; bool setParameter(std::string_view,float)override{return true;} bool setSwitch(std::string_view,std::string_view)override{return true;} bool setState(std::string_view,std::string_view)override{return true;} bool setEnvironment(std::string_view,float)override{return true;} bool preload(std::string_view)override{return true;} void unload(std::string_view)override{} void pauseAll(bool p)override{paused_=p;} [[nodiscard]] bool paused()const noexcept{return paused_;} [[nodiscard]] const std::vector<std::string>& log()const noexcept{return log_;}
private:bool paused_{};std::vector<std::string>log_;
};
class Controller final {
public: explicit Controller(std::unique_ptr<IBackend> backend=std::make_unique<NullBackend>()); void setBackend(std::unique_ptr<IBackend> backend);
    bool preview(const Project& project,std::uint64_t controlId,float gain=1.0f); bool stopTrigger(const Project& project,std::uint64_t controlId);
    bool setParameter(const Project&,std::uint64_t,float); bool setSwitch(const Project&,std::uint64_t,std::string_view); bool setState(const Project&,std::uint64_t,std::string_view); bool setEnvironment(const Project&,std::uint64_t,float);
    bool loadPreload(const Project&,std::string_view); void unloadPreload(std::string_view); void pauseAll(bool); [[nodiscard]] std::string backendName()const;
private: std::unique_ptr<IBackend> backend_;
};
}
