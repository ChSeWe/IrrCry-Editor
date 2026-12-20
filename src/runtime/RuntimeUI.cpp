#include "runtime/RuntimeUI.h"
#include "runtime/Profiler.h"
#include "core/Json.h"
#include <cstring>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <limits>
namespace irrcry::runtime {
WidgetId RuntimeUI::addWidget(RuntimeWidget w){if(w.id==0){bool ok=false;for(std::size_t n=0;n<=widgets_.size();++n){auto id=nextId_;nextId_=id==std::numeric_limits<WidgetId>::max()?1:id+1;if(id&&!widgets_.contains(id)){w.id=id;ok=true;break;}}if(!ok)return 0;}else{if(widgets_.contains(w.id))return 0;if(w.id>=nextId_)nextId_=w.id==std::numeric_limits<WidgetId>::max()?1:w.id+1;}if(w.parent&&!widgets_.contains(w.parent))return 0;if(w.parent==w.id)return 0;if(w.type==WidgetType::Button||w.type==WidgetType::Toggle||w.type==WidgetType::Slider||w.type==WidgetType::InputField||w.type==WidgetType::Dropdown)w.focusable=true;auto id=w.id;widgets_.emplace(id,std::move(w));markDirty();return id;}
bool RuntimeUI::removeWidget(WidgetId id){if(!widgets_.contains(id))return false;if(hovered_==id)emitEvent(WidgetEventType::PointerLeave,id,0,0);if(focused_==id)focus(0);std::vector<WidgetId>stack{id};for(std::size_t n=0;n<stack.size();++n)for(const auto&[child,w]:widgets_)if(w.parent==stack[n])stack.push_back(child);for(auto x:stack){widgets_.erase(x);if(hovered_==x)hovered_=0;if(pressed_==x)pressed_=0;if(focused_==x)focused_=0;}markDirty();return true;}
bool RuntimeUI::setVisible(WidgetId id,bool v){auto i=widgets_.find(id);if(i==widgets_.end())return false;if(i->second.visible==v)return true;i->second.visible=v;if(!v&&hovered_==id){emitEvent(WidgetEventType::PointerLeave,id,0,0);hovered_=0;}if(!v&&focused_==id)focus(0);markDirty();return true;}
bool RuntimeUI::setEnabled(WidgetId id,bool v){auto i=widgets_.find(id);if(i==widgets_.end())return false;i->second.enabled=v;if(!v&&focused_==id)focus(0);markDirty();return true;}
bool RuntimeUI::setBounds(WidgetId id,core::Rect2D b){auto i=widgets_.find(id);if(i==widgets_.end())return false;i->second.bounds=b;markDirty();return true;}
bool RuntimeUI::setText(WidgetId id,std::string t){auto i=widgets_.find(id);if(i==widgets_.end())return false;i->second.text=std::move(t);batchDirty_=true;return true;}
bool RuntimeUI::setValue(WidgetId id,float v){auto i=widgets_.find(id);if(i==widgets_.end())return false;v=std::clamp(std::isfinite(v)?v:0.0f,i->second.minValue,i->second.maxValue);if(i->second.value!=v){i->second.value=v;emitEvent(WidgetEventType::ValueChanged,id,0,0);batchDirty_=true;}return true;}
void RuntimeUI::setViewport(float w,float h){viewportW_=std::max(1.0f,w);viewportH_=std::max(1.0f,h);markDirty();}
void RuntimeUI::markDirty(){layoutDirty_=true;batchDirty_=true;}
const RuntimeWidget*RuntimeUI::find(WidgetId id)const noexcept{auto i=widgets_.find(id);return i==widgets_.end()?nullptr:&i->second;}
bool RuntimeUI::visibleThroughParents(const RuntimeWidget&w)const noexcept{const RuntimeWidget*c=&w;std::size_t guard=0;while(c&&guard++<=widgets_.size()){if(!c->visible)return false;if(!c->parent)return true;auto i=widgets_.find(c->parent);c=i==widgets_.end()?nullptr:&i->second;}return false;}
WidgetId RuntimeUI::hitTest(float x,float y)const noexcept{const RuntimeWidget*best=nullptr;for(const auto&[id,w]:widgets_){(void)id;if(!w.enabled||!w.hitTestVisible||!visibleThroughParents(w)||!w.bounds.contains(x,y))continue;if(!best||w.zOrder>best->zOrder||(w.zOrder==best->zOrder&&w.id>best->id))best=&w;}return best?best->id:0;}
void RuntimeUI::emitEvent(WidgetEventType t,WidgetId id,float x,float y)const{if(callback_)callback_({t,id,x,y});}
void RuntimeUI::pointerMove(float x,float y){auto next=hitTest(x,y);if(next!=hovered_){if(hovered_)emitEvent(WidgetEventType::PointerLeave,hovered_,x,y);hovered_=next;if(hovered_)emitEvent(WidgetEventType::PointerEnter,hovered_,x,y);}}
void RuntimeUI::pointerDown(float x,float y){pressed_=hitTest(x,y);if(pressed_){emitEvent(WidgetEventType::PointerDown,pressed_,x,y);auto*w=const_cast<RuntimeWidget*>(find(pressed_));if(w&&w->focusable)focus(pressed_);}}
void RuntimeUI::pointerUp(float x,float y){auto target=hitTest(x,y);if(pressed_){emitEvent(WidgetEventType::PointerUp,pressed_,x,y);if(target==pressed_)emitEvent(WidgetEventType::Click,pressed_,x,y);}pressed_=0;}
bool RuntimeUI::focus(WidgetId id){if(id&&(!find(id)||!find(id)->enabled||!find(id)->focusable||!visibleThroughParents(*find(id))))return false;if(focused_==id)return true;if(focused_){if(auto*w=const_cast<RuntimeWidget*>(find(focused_)))w->focused=false;emitEvent(WidgetEventType::FocusLost,focused_,0,0);}focused_=id;if(focused_){if(auto*w=const_cast<RuntimeWidget*>(find(focused_)))w->focused=true;emitEvent(WidgetEventType::FocusGained,focused_,0,0);}batchDirty_=true;return true;}
bool RuntimeUI::focusNext(bool reverse){std::vector<WidgetId>items;for(const auto&[id,w]:widgets_)if(w.focusable&&w.enabled&&visibleThroughParents(w))items.push_back(id);std::sort(items.begin(),items.end(),[&](auto a,auto b){const auto&x=widgets_.at(a);const auto&y=widgets_.at(b);return x.zOrder==y.zOrder?a<b:x.zOrder<y.zOrder;});if(items.empty()){focus(0);return false;}auto i=std::find(items.begin(),items.end(),focused_);std::size_t n=i==items.end()?0:static_cast<std::size_t>(i-items.begin());if(reverse)n=(i==items.end()||n==0)?items.size()-1:n-1;else n=(i==items.end()?0:(n+1)%items.size());return focus(items[n]);}
void RuntimeUI::layoutChildren(WidgetId parent,const core::Rect2D&parentRect){
 std::vector<RuntimeWidget*> children;
 for(auto&[id,w]:widgets_)if(w.parent==parent&&w.visible)children.push_back(&w);
 std::sort(children.begin(),children.end(),[](auto*a,auto*b){return a->zOrder==b->zOrder?a->id<b->id:a->zOrder<b->zOrder;});
 const RuntimeWidget* container=parent?find(parent):nullptr;
 const auto type=container?container->type:WidgetType::Canvas;
 const float spacing=theme_.spacing;
 float cursor=0;
 const std::size_t count=children.size();
 std::size_t gridCols=container?std::max<std::size_t>(1,container->gridColumns):1;
 float totalFlex=0.0f,fixedMain=spacing*static_cast<float>(count?count-1:0);
 if(type==WidgetType::VerticalBox||type==WidgetType::HorizontalBox){
     for(const auto* child:children){
         totalFlex+=std::max(0.0f,child->flexGrow);
         if(child->flexGrow<=0.0f){
             const float preferred=type==WidgetType::VerticalBox?(child->preferredSize.y>0?child->preferredSize.y:30.0f):(child->preferredSize.x>0?child->preferredSize.x:100.0f);
             fixedMain+=preferred+(type==WidgetType::VerticalBox?child->margins.top+child->margins.bottom:child->margins.left+child->margins.right);
         }
     }
 }
 const float mainAvailable=std::max(0.0f,(type==WidgetType::VerticalBox?parentRect.h:parentRect.w)-fixedMain);
 for(std::size_t n=0;n<count;++n){
     auto&w=*children[n];core::Rect2D r{};
     const float ml=w.margins.left,mr=w.margins.right,mt=w.margins.top,mb=w.margins.bottom;
     if(type==WidgetType::VerticalBox){
         const float preferred=w.preferredSize.y>0?w.preferredSize.y:30.0f;
         const float h=w.flexGrow>0.0f&&totalFlex>0.0f?mainAvailable*w.flexGrow/totalFlex:preferred;
         r={parentRect.x+ml,parentRect.y+cursor+mt,parentRect.w-ml-mr,std::max(0.0f,h-mt-mb)};cursor+=h+spacing;
     }
     else if(type==WidgetType::HorizontalBox){
         const float preferred=w.preferredSize.x>0?w.preferredSize.x:100.0f;
         const float width=w.flexGrow>0.0f&&totalFlex>0.0f?mainAvailable*w.flexGrow/totalFlex:preferred;
         r={parentRect.x+cursor+ml,parentRect.y+mt,std::max(0.0f,width-ml-mr),parentRect.h-mt-mb};cursor+=width+spacing;
     }
 else if(type==WidgetType::GridLayout){const float cellW=parentRect.w/static_cast<float>(gridCols);const std::size_t rows=(count+gridCols-1)/gridCols;const float cellH=rows?parentRect.h/static_cast<float>(rows):parentRect.h;const std::size_t col=n%gridCols,row=n/gridCols;r={parentRect.x+float(col)*cellW+ml,parentRect.y+float(row)*cellH+mt,cellW-ml-mr,cellH-mt-mb};}
 else if(type==WidgetType::Overlay||type==WidgetType::ScrollView||type==WidgetType::Canvas||!container){r={parentRect.x+ml,parentRect.y+mt,parentRect.w-ml-mr,parentRect.h-mt-mb};}
 else {const float x0=parentRect.x+parentRect.w*w.anchors.min.x+ml,y0=parentRect.y+parentRect.h*w.anchors.min.y+mt;const float x1=parentRect.x+parentRect.w*w.anchors.max.x-mr,y1=parentRect.y+parentRect.h*w.anchors.max.y-mb;r={x0,y0,std::max(0.0f,x1-x0),std::max(0.0f,y1-y0)};if(r.w==0)r.w=w.preferredSize.x;if(r.h==0)r.h=w.preferredSize.y;}
 if(w.type==WidgetType::Panel||w.type==WidgetType::VerticalBox||w.type==WidgetType::HorizontalBox||w.type==WidgetType::GridLayout||w.type==WidgetType::Overlay||w.type==WidgetType::ScrollView||w.type==WidgetType::Canvas){r.x+=w.padding.left;r.y+=w.padding.top;r.w=std::max(0.0f,r.w-w.padding.left-w.padding.right);r.h=std::max(0.0f,r.h-w.padding.top-w.padding.bottom);}
 if(type!=WidgetType::VerticalBox&&type!=WidgetType::HorizontalBox&&type!=WidgetType::GridLayout){r.x-=r.w*w.anchors.pivot.x;r.y-=r.h*w.anchors.pivot.y;}
 w.bounds=r;layoutChildren(w.id,r);
 }
}
bool RuntimeUI::layout(){if(!layoutDirty_)return false;std::vector<WidgetId>roots;for(auto&[id,w]:widgets_)if(w.parent==0)roots.push_back(id);for(auto id:roots){auto&w=widgets_.at(id);core::Rect2D r{0,0,viewportW_,viewportH_};if(w.type!=WidgetType::Canvas&&w.anchors.max.x==w.anchors.min.x&&w.anchors.max.y==w.anchors.min.y&&w.preferredSize.x>0&&w.preferredSize.y>0)r={w.bounds.x,w.bounds.y,w.preferredSize.x,w.preferredSize.y};w.bounds=r;core::Rect2D inner{r.x+w.padding.left,r.y+w.padding.top,std::max(0.0f,r.w-w.padding.left-w.padding.right),std::max(0.0f,r.h-w.padding.top-w.padding.bottom)};layoutChildren(id,inner);}layoutDirty_=false;batchDirty_=true;return true;}
void RuntimeUI::addQuad(UIBatch& b,const core::Rect2D& r,core::ColorRGBA c,float u0,float v0,float u1,float v1) {
    const auto base=static_cast<std::uint32_t>(b.vertices.size());
    b.vertices.push_back({r.x,r.y,u0,v0,c});
    b.vertices.push_back({r.x+r.w,r.y,u1,v0,c});
    b.vertices.push_back({r.x+r.w,r.y+r.h,u1,v1,c});
    b.vertices.push_back({r.x,r.y+r.h,u0,v1,c});
    b.indices.insert(b.indices.end(),{base,base+1,base+2,base,base+2,base+3});
}
void RuntimeUI::addNineSlice(UIBatch& batch,const RuntimeWidget& widget,core::ColorRGBA color) {
    // slice is expressed as normalized UV border fractions [0,1]. Keeping the
    // same fractions in destination space is stable without requiring texture IO.
    float left=std::clamp(widget.slice.left,0.0f,0.49f);
    float right=std::clamp(widget.slice.right,0.0f,0.49f);
    float top=std::clamp(widget.slice.top,0.0f,0.49f);
    float bottom=std::clamp(widget.slice.bottom,0.0f,0.49f);
    if(left+right>1.0f){const float scale=1.0f/(left+right);left*=scale;right*=scale;}
    if(top+bottom>1.0f){const float scale=1.0f/(top+bottom);top*=scale;bottom*=scale;}
    const auto& r=widget.bounds;
    const float xs[4]{r.x,r.x+r.w*left,r.x+r.w*(1.0f-right),r.x+r.w};
    const float ys[4]{r.y,r.y+r.h*top,r.y+r.h*(1.0f-bottom),r.y+r.h};
    const float us[4]{0.0f,left,1.0f-right,1.0f};
    const float vs[4]{0.0f,top,1.0f-bottom,1.0f};
    for(int y=0;y<3;++y)for(int x=0;x<3;++x){
        if(xs[x+1]<=xs[x]||ys[y+1]<=ys[y])continue;
        addQuad(batch,{xs[x],ys[y],xs[x+1]-xs[x],ys[y+1]-ys[y]},color,us[x],vs[y],us[x+1],vs[y+1]);
    }
}
const std::vector<UIBatch>& RuntimeUI::buildBatches() {
    Profiler::Scope profile(Profiler::global(), "UI.BuildBatches");
    layout();
    if(!batchDirty_) return batches_;
    batches_.clear(); textCommands_.clear();
    std::vector<const RuntimeWidget*> order;
    for(const auto& [id,w]:widgets_){(void)id;if(w.visible&&visibleThroughParents(w))order.push_back(&w);}
    std::sort(order.begin(),order.end(),[](auto*a,auto*b){return a->zOrder==b->zOrder?a->id<b->id:a->zOrder<b->zOrder;});
    std::map<std::string,std::size_t,std::less<>> byTexture;
    for(auto* w:order) {
        const bool defaultColor=w->color==core::ColorRGBA{255,255,255,255};
        const auto textColor=w->focused?theme_.accent:(defaultColor?theme_.text:w->color);
        if(w->type==WidgetType::Text||!w->text.empty())
            textCommands_.push_back({w->bounds,w->text,textColor,theme_.fontSize});
        if(w->type==WidgetType::Text||w->type==WidgetType::Canvas||w->type==WidgetType::VerticalBox||
           w->type==WidgetType::HorizontalBox||w->type==WidgetType::GridLayout||
           w->type==WidgetType::Overlay||w->type==WidgetType::ScrollView) continue;
        const std::string texture=w->texture;
        auto [it,inserted]=byTexture.emplace(texture,batches_.size());
        if(inserted)batches_.push_back({texture,{},{}});
        auto color=w->enabled?w->color:theme_.disabled;
        if(w->enabled&&defaultColor) {
            if(w->type==WidgetType::Panel)color=theme_.panel;
            else if(w->type==WidgetType::Button)color=theme_.accent;
        }
        auto& batch=batches_[it->second];
        if(w->nineSlice&&!texture.empty())addNineSlice(batch,*w,color);
        else addQuad(batch,w->bounds,color);
        if(w->type==WidgetType::Slider||w->type==WidgetType::ProgressBar){
            auto fill=w->bounds;
            fill.w*=std::clamp((w->value-w->minValue)/std::max(0.0001f,w->maxValue-w->minValue),0.0f,1.0f);
            addQuad(batch,fill,theme_.accent);
        }
    }
    batchDirty_=false;
    return batches_;
}

std::string RuntimeUI::serializeLayout() const {
    using core::json::Value;
    Value root(Value::Object{}); root["schemaVersion"]=2; root["viewport"] = Value::Array{Value(viewportW_),Value(viewportH_)};
    Value theme(Value::Object{}); auto color=[](core::ColorRGBA c){return Value::Array{Value(int(c.r)),Value(int(c.g)),Value(int(c.b)),Value(int(c.a))};};
    theme["panel"]=color(theme_.panel); theme["text"]=color(theme_.text); theme["accent"]=color(theme_.accent); theme["disabled"]=color(theme_.disabled); theme["fontSize"]=theme_.fontSize; theme["spacing"]=theme_.spacing; root["theme"]=std::move(theme);
    Value::Array widgets; std::vector<const RuntimeWidget*> ordered; ordered.reserve(widgets_.size());
    for(const auto& [id,w]:widgets_){(void)id;ordered.push_back(&w);} std::sort(ordered.begin(),ordered.end(),[](auto*a,auto*b){return a->id<b->id;});
    for(const auto*w:ordered){Value v(Value::Object{});v["id"]=int(w->id);v["parent"]=int(w->parent);v["type"]=int(w->type);v["name"]=w->name;v["text"]=w->text;v["texture"]=w->texture;
      v["bounds"]=Value::Array{Value(w->bounds.x),Value(w->bounds.y),Value(w->bounds.w),Value(w->bounds.h)};v["preferredSize"]=Value::Array{Value(w->preferredSize.x),Value(w->preferredSize.y)};
      v["anchors"]=Value::Array{Value(w->anchors.min.x),Value(w->anchors.min.y),Value(w->anchors.max.x),Value(w->anchors.max.y),Value(w->anchors.pivot.x),Value(w->anchors.pivot.y)};
      v["margins"]=Value::Array{Value(w->margins.left),Value(w->margins.top),Value(w->margins.right),Value(w->margins.bottom)};v["padding"]=Value::Array{Value(w->padding.left),Value(w->padding.top),Value(w->padding.right),Value(w->padding.bottom)};
      v["color"]=color(w->color);v["zOrder"]=w->zOrder;v["visible"]=w->visible;v["enabled"]=w->enabled;v["hitTestVisible"]=w->hitTestVisible;v["focusable"]=w->focusable;v["checked"]=w->checked;v["value"]=w->value;v["minValue"]=w->minValue;v["maxValue"]=w->maxValue;v["flexGrow"]=w->flexGrow;v["gridColumns"]=int(w->gridColumns);v["nineSlice"]=w->nineSlice;v["slice"]=Value::Array{Value(w->slice.left),Value(w->slice.top),Value(w->slice.right),Value(w->slice.bottom)};widgets.push_back(std::move(v));
    }
    root["widgets"]=std::move(widgets);return core::json::dump(root,2);
}
bool RuntimeUI::deserializeLayout(std::string_view source,std::string*error){
    using core::json::Value;try{auto root=core::json::Parser(source).parse();if(!root.isObject())throw std::runtime_error("UI layout root must be an object");std::uint32_t version{};if(!core::json::asUInt(root.get("schemaVersion"),version)||version!=2)throw std::runtime_error("unsupported UI layout schemaVersion");auto arrayOf=[](const Value*v,std::size_t n,const char*name){if(!v||!v->isArray()||v->array().size()!=n)throw std::runtime_error(std::string("invalid ")+name);return v->array();};auto num=[](const Value&v){if(!v.isNumber()||!std::isfinite(v.number()))throw std::runtime_error("non-finite or invalid UI layout number");return static_cast<float>(v.number());};auto integer=[](const Value&v,int fallback=0){if(!v.isNumber()||std::floor(v.number())!=v.number()||v.number()<0||v.number()>1000000000.0) return fallback;return static_cast<int>(v.number());};
      float vw=viewportW_,vh=viewportH_;if(auto p=root.get("viewport")){const auto&a=arrayOf(p,2,"viewport");vw=std::max(1.0f,num(a[0]));vh=std::max(1.0f,num(a[1]));}
      UITheme theme=theme_;if(auto t=root.get("theme")){auto readColor=[&](const char*k,core::ColorRGBA&dst){if(auto c=t->get(k)){const auto&a=arrayOf(c,4,k);auto chan=[&](const Value&v){return static_cast<std::uint8_t>(std::clamp(integer(v),0,255));};dst={chan(a[0]),chan(a[1]),chan(a[2]),chan(a[3])};}};readColor("panel",theme.panel);readColor("text",theme.text);readColor("accent",theme.accent);readColor("disabled",theme.disabled);if(auto v=t->get("fontSize"))theme.fontSize=std::clamp(num(*v),6.0f,96.0f);if(auto v=t->get("spacing"))theme.spacing=std::clamp(num(*v),0.0f,128.0f);}
      const auto* wa=root.get("widgets");if(!wa||!wa->isArray()||wa->array().size()>100000)throw std::runtime_error("widgets must be an array with at most 100000 entries");std::unordered_map<WidgetId,RuntimeWidget> parsed;WidgetId maxId=0;
      for(const auto&v:wa->array()){if(!v.isObject())throw std::runtime_error("widget entry must be an object");RuntimeWidget w;auto idv=v.get("id"),typev=v.get("type");if(!idv||!typev)throw std::runtime_error("widget id/type missing");int id=integer(*idv),type=integer(*typev,-1);if(id<=0||type<0||type>static_cast<int>(WidgetType::Overlay))throw std::runtime_error("invalid widget id/type");w.id=static_cast<WidgetId>(id);w.type=static_cast<WidgetType>(type);w.parent=static_cast<WidgetId>(std::max(0,integer(v.get("parent")?*v.get("parent"):Value(0))));
        core::json::asString(v.get("name"),w.name);core::json::asString(v.get("text"),w.text);core::json::asString(v.get("texture"),w.texture);
        auto read2=[&](const char*k,core::Vec2&out){if(auto q=v.get(k)){const auto&a=arrayOf(q,2,k);out={num(a[0]),num(a[1])};}};auto read4=[&](const char*k,core::Rect2D&out){if(auto q=v.get(k)){const auto&a=arrayOf(q,4,k);out={num(a[0]),num(a[1]),num(a[2]),num(a[3])};}};auto readInsets=[&](const char*k,Insets&out){if(auto q=v.get(k)){const auto&a=arrayOf(q,4,k);out={num(a[0]),num(a[1]),num(a[2]),num(a[3])};}};read2("preferredSize",w.preferredSize);read4("bounds",w.bounds);readInsets("margins",w.margins);readInsets("padding",w.padding);readInsets("slice",w.slice);
        if(auto q=v.get("anchors")){const auto&a=arrayOf(q,6,"anchors");w.anchors.min={num(a[0]),num(a[1])};w.anchors.max={num(a[2]),num(a[3])};w.anchors.pivot={num(a[4]),num(a[5])};}
        if(auto q=v.get("color")){const auto&a=arrayOf(q,4,"color");auto c=[&](const Value&x){return static_cast<std::uint8_t>(std::clamp(integer(x),0,255));};w.color={c(a[0]),c(a[1]),c(a[2]),c(a[3])};}
        auto boolean=[&](const char*k,bool&dst){if(auto q=v.get(k)){if(!q->isBool())throw std::runtime_error(std::string("invalid ")+k);dst=q->boolean();}};boolean("visible",w.visible);boolean("enabled",w.enabled);boolean("hitTestVisible",w.hitTestVisible);boolean("focusable",w.focusable);boolean("checked",w.checked);boolean("nineSlice",w.nineSlice);
        if(auto q=v.get("zOrder")) w.zOrder=integer(*q);
        if(auto q=v.get("value")) w.value=num(*q);
        if(auto q=v.get("minValue")) w.minValue=num(*q);
        if(auto q=v.get("maxValue")) w.maxValue=num(*q);
        if(auto q=v.get("flexGrow")) w.flexGrow=std::max(0.0f,num(*q));
        if(auto q=v.get("gridColumns")) w.gridColumns=static_cast<std::uint32_t>(std::clamp(integer(*q,2),1,256));
        if(w.bounds.w<0||w.bounds.h<0||w.maxValue<w.minValue)
            throw std::runtime_error("invalid widget geometry or range");
        if(!parsed.emplace(w.id,std::move(w)).second)
            throw std::runtime_error("duplicate widget id");
        maxId=std::max(maxId,static_cast<WidgetId>(id));
      }
      for(const auto&[id,w]:parsed){if(w.parent&&!parsed.contains(w.parent))throw std::runtime_error("widget parent does not exist");std::size_t depth=0;WidgetId p=w.parent;while(p){if(p==id)throw std::runtime_error("widget parent cycle");auto it=parsed.find(p);if(it==parsed.end())break;p=it->second.parent;if(++depth>parsed.size())throw std::runtime_error("widget hierarchy cycle");}}
      widgets_=std::move(parsed);nextId_=maxId==std::numeric_limits<WidgetId>::max()?1:maxId+1;hovered_=pressed_=focused_=0;viewportW_=vw;viewportH_=vh;theme_=theme;markDirty();return true;
    }catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool RuntimeUI::saveLayoutAsset(const std::filesystem::path&path,assetfmt::Guid guid,std::string*error)const{auto text=serializeLayout();assetfmt::Asset asset;asset.type=assetfmt::AssetType::UILayout;asset.guid=guid;assetfmt::Chunk chunk;chunk.id=assetfmt::ChunkData;chunk.bytes.resize(text.size());std::memcpy(chunk.bytes.data(),text.data(),text.size());asset.chunks.push_back(std::move(chunk));return assetfmt::writeEAsset(path,asset,error);}
void RuntimeUI::clear(){widgets_.clear();hovered_=pressed_=focused_=0;markDirty();}
} // namespace irrcry::runtime
