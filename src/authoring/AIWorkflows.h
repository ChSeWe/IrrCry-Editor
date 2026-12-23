#pragma once

#include "core/Types.h"
#include "graph/GraphModel.h"

#include <cstdint>
#include <functional>
#include <map>
#include <future>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <variant>
#include <mutex>

namespace irrcry::authoring::schematyc {
using FieldValue = std::variant<bool, std::int64_t, double, std::string, core::Vec3>;
struct Field final { std::string name; FieldValue defaultValue{false}; bool required{true}; };
struct ComponentType final { std::string id; std::string displayName; std::vector<Field> fields; };
struct ComponentInstance final { std::string typeId; std::map<std::string,FieldValue,std::less<>> values; };
struct EntityClass final { std::string guid; std::string name; std::vector<ComponentInstance> components; graph::Graph logic; };
struct Validation final { std::vector<std::string> errors; std::vector<std::string> warnings; [[nodiscard]] bool ok()const noexcept{return errors.empty();} };
class Registry final {
public: bool registerType(ComponentType type); const ComponentType* find(std::string_view id)const noexcept;
    [[nodiscard]] Validation validate(const EntityClass& entity)const;
    [[nodiscard]] std::string serialize(const EntityClass& entity)const;
    bool deserialize(std::string_view json,EntityClass& out,std::string* error=nullptr)const;
    [[nodiscard]] static std::string generateGuid();
private: std::unordered_map<std::string,ComponentType> types_;
};
}

namespace irrcry::authoring::behavior {
enum class NodeKind : std::uint8_t { Sequence, Selector, Inverter, ConditionBool, ConditionFloat, Action, Wait, Succeed, Fail };
enum class Status : std::uint8_t { Invalid, Running, Success, Failure };
using BlackboardValue = std::variant<bool, double, std::int64_t, std::string, core::Vec3>;
using Blackboard = std::unordered_map<std::string,BlackboardValue>;
struct Node final { std::uint32_t id{}; NodeKind kind{NodeKind::Sequence}; std::vector<std::uint32_t> children; std::string key; bool expectedBool{true}; double threshold{}; bool greater{true}; double waitSeconds{}; };
class Tree final {
public: bool add(Node node); bool remove(std::uint32_t id); [[nodiscard]] const Node* find(std::uint32_t id)const noexcept;
    bool setRoot(std::uint32_t id)noexcept; [[nodiscard]] std::vector<std::string> validate()const;
    using Action = std::function<Status(std::string_view,Blackboard&,double)>;
    Status tick(Blackboard& blackboard,double dt,const Action& action);
    void reset()noexcept;
    [[nodiscard]] std::string toJson()const;
    bool fromJson(std::string_view json,std::string* error=nullptr);
private: Status tickNode(std::uint32_t id,Blackboard&,double,const Action&,unsigned depth);
    std::unordered_map<std::uint32_t,Node> nodes_; std::unordered_map<std::uint32_t,double> timers_; std::unordered_map<std::uint32_t,std::size_t> runningChildren_; std::uint32_t root_{};
};
}

namespace irrcry::authoring::smartobject {
struct Slot final { std::string id; std::string userType; std::vector<std::string> tags; bool enabled{true}; std::string reservedBy; double reservationEnd{}; };
struct Object final { std::uint64_t id{}; core::Vec3 position{}; std::vector<std::string> tags; std::vector<Slot> interactionSlots; bool enabled{true}; };
struct Reservation final { std::uint64_t objectId{}; std::string slotId; std::string userId; double expiresAt{}; };
class World final {
public: bool upsert(Object object); bool remove(std::uint64_t id); void expire(double now);
    [[nodiscard]] std::string toJson() const;
    bool fromJson(std::string_view json, std::string* error=nullptr);
    [[nodiscard]] std::optional<Reservation> acquire(std::string userId,std::string_view userType,core::Vec3 position,const std::vector<std::string>& requiredTags,double now,double duration);
    bool release(std::string_view userId); [[nodiscard]] const std::vector<Object>& objects()const noexcept{return objects_;}
private: std::vector<Object> objects_; std::vector<Reservation> reservations_;
};
}

namespace irrcry::authoring::uqs {
struct Item final { core::Vec3 position{}; std::uint64_t entityId{}; std::string type; std::map<std::string,double,std::less<>> numeric; };
using Context = std::map<std::string,core::Vec3,std::less<>>;
struct Pos3 final { core::Vec3 value{}; }; struct Ofs3 final { core::Vec3 value{}; }; struct Dir3 final { core::Vec3 value{}; };
using TypedValue = std::variant<Pos3,Ofs3,Dir3>;
using TypedContext = std::map<std::string,TypedValue,std::less<>>;
struct Result final { Item item; double score{}; std::vector<double> ruleScores; };
struct Evaluator final { std::string name; double weight{1.0}; bool deferred{false}; std::function<double(const Item&,const Context&)> evaluate; std::function<std::future<double>(Item,Context)> evaluateDeferred; };
struct Query final { std::string name; std::string querierContext{"querier"}; std::vector<Item> sourceItems; std::vector<Evaluator> evaluators; std::size_t maximumResults{32}; std::function<std::vector<Item>(const Context&,const std::vector<Result>&)> generator; };
struct History final { std::string queryName; double timestamp{}; std::vector<Result> results; };
class Engine final {
public: std::vector<Result> run(const Query&,const Context&,double timestamp);
    std::future<std::vector<Result>> runAsync(Query query,Context context,double timestamp);
    std::vector<Result> runTyped(const Query&,const TypedContext&,double timestamp,std::string* error=nullptr);
    [[nodiscard]] std::optional<core::Vec3> historyItemPosition(std::size_t historyIndex,std::size_t resultIndex)const;
    [[nodiscard]] std::vector<History> history() const;
    [[nodiscard]] std::string saveHistoryJson()const;
    bool loadHistoryJson(std::string_view json,std::string* error=nullptr);
private: mutable std::mutex mutex_; std::vector<History> history_; std::vector<Result> lastResults_;
};
}

namespace irrcry::authoring::drs {
using Value = std::variant<bool,double,std::int64_t,std::string>;
using Context = std::map<std::string,Value,std::less<>>;
struct Condition final { std::string key; Value expected{false}; bool negate{false}; };
struct Response final { std::string id; std::string action; std::map<std::string,Value,std::less<>> parameters; };
struct Rule final { std::string id; int priority{}; double cooldown{}; std::vector<Condition> conditions; std::vector<Response> responses; };
class System final {
public: bool addRule(Rule rule); bool removeRule(std::string_view id); void set(std::string key,Value value); void advance(double dt);
    [[nodiscard]] std::optional<Response> evaluate();
    [[nodiscard]] std::vector<Response> evaluateAll();
    [[nodiscard]] const Context& context()const noexcept{return context_;}
    [[nodiscard]] std::string toJson() const;
    bool fromJson(std::string_view json, std::string* error=nullptr);
    [[nodiscard]] const std::vector<Rule>& rules() const noexcept { return rules_; }
private: std::vector<Rule> rules_; Context context_; std::unordered_map<std::string,double> cooldowns_;
};
}

