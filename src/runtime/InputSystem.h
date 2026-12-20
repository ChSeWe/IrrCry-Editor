#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
namespace irrcry::events { class EventBus; }
namespace irrcry::runtime {
enum class InputDevice : std::uint8_t { Keyboard, MouseButton, GamepadButton, GamepadAxis };
enum class InputActionType : std::uint8_t { Button, Value, PassThrough };
enum class InputInteraction : std::uint8_t { Press, Release, Hold, Tap, MultiTap, SlowTap };
enum class InputProcessor : std::uint8_t { Deadzone, Invert, Scale, Clamp, NormalizeVector2 };
enum class InputComposite : std::uint8_t { None, Vector2WASD, Vector2Dpad, Axis1D };
struct ProcessorConfig { InputProcessor type{InputProcessor::Deadzone};float a{0.15f},b{1.0f}; };
struct InputBinding final {
    std::string action; InputDevice device{InputDevice::Keyboard}; int code{0};float scale{1.0f};float deadZone{0.15f};
    InputComposite composite{InputComposite::None};std::string part;std::string controlScheme;
    InputInteraction interaction{InputInteraction::Press};float interactionTime{0.35f};std::vector<ProcessorConfig> processors;
};
struct InputActionDefinition { std::string name;InputActionType type{InputActionType::Button};float pressPoint{0.5f};bool enabled{true}; };
struct InputActionMap { std::string name;std::vector<InputActionDefinition> actions;std::vector<InputBinding> bindings; };
struct InputValue { float x{},y{}; };
class InputSystem final {
public:
    void bind(InputBinding binding);void unbindAction(const std::string& action);void clearBindings();
    void setButton(InputDevice device,int code,bool down);void setAxis(int code,float value);void focusLost()noexcept;void endFrame()noexcept;
    [[nodiscard]] bool down(const std::string& action)const;[[nodiscard]] bool pressed(const std::string& action)const;[[nodiscard]] bool released(const std::string& action)const;[[nodiscard]] float axis(const std::string& action)const;
    [[nodiscard]] const std::vector<InputBinding>& bindings()const noexcept{return m_bindings;}

    bool addActionMap(InputActionMap map);bool setActiveMap(const std::string& name);[[nodiscard]]std::string activeMap()const{return m_activeMap;}
    bool defineAction(const std::string&map,InputActionDefinition action);bool addMapBinding(const std::string&map,InputBinding binding);
    void update(float deltaSeconds);
    void setEventBus(events::EventBus* bus) noexcept { m_eventBus = bus; }
    [[nodiscard]]bool actionDown(const std::string&action)const;[[nodiscard]]bool actionPressed(const std::string&action)const;[[nodiscard]]bool actionReleased(const std::string&action)const;[[nodiscard]]InputValue value(const std::string&action)const;
    [[nodiscard]]std::string detectedControlScheme()const{return m_detectedScheme;}
    bool applyBindingOverride(const std::string&map,const std::string&action,std::size_t bindingIndex,InputBinding replacement);
    [[nodiscard]]std::string exportOverridesJson()const;bool importOverridesJson(const std::string&json,std::string*error=nullptr);
    [[nodiscard]]std::string serializeActionMapsJson()const;bool deserializeActionMapsJson(const std::string&json,std::string*error=nullptr);
    [[nodiscard]]const std::map<std::string,InputActionMap,std::less<>>& actionMaps()const noexcept{return m_maps;}
private:
    using PhysicalKey=std::uint64_t;
    struct ActionState{InputValue value{},previous{};float held{},tapElapsed{};int tapCount{};bool rawDown{},down{},pressed{},released{};};
    struct BindingState{float held{},tapElapsed{};int tapCount{};bool rawDown{},active{};};
    [[nodiscard]]static PhysicalKey makeKey(InputDevice device,int code)noexcept;[[nodiscard]]bool evaluate(const InputBinding&,bool previous)const;[[nodiscard]]InputValue evaluateBindingValue(const InputBinding&)const;[[nodiscard]]InputValue evaluateMapAction(const InputActionMap&,const InputActionDefinition&)const;[[nodiscard]]static InputValue process(InputValue,const InputBinding&);
    std::vector<InputBinding>m_bindings;std::unordered_map<PhysicalKey,bool>m_currentButtons,m_previousButtons;std::unordered_map<int,float>m_currentAxes,m_previousAxes;
    std::map<std::string,InputActionMap,std::less<>>m_maps;std::map<std::string,std::vector<BindingState>,std::less<>>m_bindingStates;std::string m_activeMap,m_detectedScheme{"Keyboard&Mouse"};std::map<std::string,ActionState,std::less<>>m_actionStates;
    events::EventBus* m_eventBus{};
};
} // namespace irrcry::runtime
