/// @file

#include "MasterProcessor.hpp"
using namespace opxy;
namespace opxy { namespace platform { namespace master_processor {
/// State presented by the master filter controls.
Menu menu = {};
namespace {
u32 pending_project; /**< Project awaiting delivery to its owner. */
Saved pending; /**< Its choice. */
/// The current project's choice while its processor is not active: it plays and shows stock's EQ, and is saved as it
/// was, so turning the processor's file off for a while loses nothing.
Saved kept;
/// @brief Compare two names.
/// @param a One name, NUL-terminated.
/// @param b The other.
/// @return Whether they are equal.
bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
/// @brief Copy a name, cut to fit with its NUL.
/// @param to Set to the name.
/// @param from The name, NUL-terminated.
template <u32 kBytes> void copy(char (&to)[kBytes], const char* from) {
    u32 n = 0;
    for (; n + 1 < sizeof to && from[n]; ++n) to[n] = from[n];
    to[n] = 0;
}
}
const Registration* registration(u32 type) {
    return type ? sdkExtensionsMaster(type - 1) : nullptr;
}
u32 first_processor() {
    for (u32 type = 0; (type = sdkExtensionsNext(type));) if (registration(type)) return type;
    return 0;
}
/// @brief Parameter descriptors in declaration order.
/// @param count Number of valid elements.
/// @param type Firmware type discriminator.
/// @return Pointer into the storage used for master-bus processing.
const Parameter* parameters(u32& count, u32 type) {
    const Registration* const entry = registration(type);
    count = entry ? entry->parameterCount : 0;
    return entry ? entry->parameters : nullptr;
}
/// @brief Parameter descriptors in declaration order.
/// @param count Number of valid elements.
/// @return The current processor's, or the first's while the EQ plays.
const Parameter* parameters(u32& count) { return parameters(count, menu.type ? menu.type : first_processor()); }
/// @brief Clear pending during master-bus processing.
void clear_pending() { pending_project = 0; }
/// @brief Selection observed by this update.
/// @return Computed state for this operation.
State current() {
    if (!menu.initialized) menu.reset();
    State state = {}; state.type = menu.type;
    for (u32 i=0;i<parameter_slots;++i) state.values[i]=menu.values[i];
    return state;
}
/// @brief Resolve defaults for master-bus processing.
/// @param type Firmware type discriminator.
/// @return Computed state for this operation.
State defaults(u32 type) {
    State state = {}; state.type = registration(type) ? type : 0;
    u32 count=0; const Parameter* p=parameters(count,state.type ? state.type : first_processor());
    for(u32 i=0;i<count;++i)state.values[i]=p[i].initial;
    return state;
}
/// @brief Keep a project's choice until stock switches to the project.
/// @param project Current project binding, invalidated on project change.
/// @param saved Its companion's choice.
void loaded_state(u32 project,const Saved& saved) {pending_project=project;pending=saved;}
/// @brief Take the current project's kept choice, once the processor it names is active. The EQ's values are the
///     first processor's: they wait too, until that one has them all. A project saved before a choice named its
///     parameters (ProjectLoad.cpp master_section) has one value, "sweep": the first parameter's, whatever its name.
/// @param state Set to the choice.
/// @return Whether there was one to take.
bool adopt(State& state) {
    if(!kept.owner[0])return false;
    u32 type=0;
    const bool eq=same(kept.owner,"eq");
    if(!eq) {
        for(u32 n=0;!type && (n=sdkExtensionsNext(n));)if(const auto* p=registration(n))if(same(p->id,kept.owner))type=n;
        if(!type)return false;
    }
    State found=defaults(type);
    u32 count=0;const Parameter* p=parameters(count,eq ? first_processor() : type);
    for(u32 v=0;v<kept.count;++v) {
        u32 slot=0;
        while(slot<count && !same(p[slot].id,kept.values[v].id))++slot;
        if(slot==count && count && kept.count==1 && same(kept.values[v].id,"sweep"))slot=0;
        if(slot<count)found.values[slot]=kept.values[v].value;
        else if(eq)return false;
    }
    kept.owner[0]=0;state=found;return true;
}
/// @brief Restore state during master-bus processing.
/// @param project Current project binding, invalidated on project change.
/// @return Computed state for this operation.
State restore_state(u32 project) {
    if(project && project==pending_project)kept=pending;else kept.owner[0]=0;
    clear_pending();
    State state;
    return adopt(state) ? state : defaults();
}
/// @brief The choice to save with the current project: the kept one, else what plays now.
/// @param saved Set to it.
/// @param plays Set to whether it is what plays now.
/// @return Whether there is one: not with no processor and nothing kept.
bool save_state(Saved& saved, bool& plays) {
    plays=!kept.owner[0];
    if(!plays){saved=kept;return true;}
    if(!first_processor())return false;
    const State now=current();
    const Registration* const entry=registration(now.type);
    copy(saved.owner,entry ? entry->id : "eq");
    copy(saved.mod,sdkExtensionsMasterMod((entry ? now.type : first_processor())-1));
    const Parameter* p=parameters(saved.count);
    for(u32 i=0;i<saved.count;++i){copy(saved.values[i].id,p[i].id);saved.values[i].value=now.values[i];}
    return true;
}
u32 Menu::signature() const {
    u32 hash=type;
    for(u32 i=0;i<parameter_slots;++i)hash=(hash^static_cast<u32>(values[i]))*16777619u;
    return hash;
}
void Menu::reset() {
    initialized=true;
    bank_count=0;
    const State initial=defaults();
    for(u32 i=0;i<parameter_slots;++i)values[i]=initial.values[i];
    for(u32 i=0;i<page_controls;++i)shown[i]=i;
    type=candidate=0;open=false;
}
Menu::Bank* Menu::bank(u32 of){
    for(u32 i=0;i<bank_count;++i)if(banks[i].type==of)return &banks[i];
    return nullptr;
}
void Menu::show(){if(!initialized)reset();candidate=type;open=true;}
void Menu::confirm(){
    if(open) {
        kept.owner[0]=0;
        const u32 next=registration(candidate) ? candidate : 0;
        if(next!=type) {
            const auto owner=[](u32 of){return of ? of : first_processor();};  // the EQ shows the first one's values
            Bank* left=bank(owner(type));
            if(!left && banks.fits(bank_count+1))(left=&banks[bank_count++])->type=owner(type);
            for(u32 i=0;left && i<parameter_slots;++i)left->values[i]=values[i];
            type=next;
            const State initial=defaults(type);
            const Bank* const kept_values=bank(owner(type));
            for(u32 i=0;i<parameter_slots;++i)values[i]=kept_values ? kept_values->values[i] : initial.values[i];
            for(u32 i=0;i<page_controls;++i)shown[i]=i;
        }
    }
    open=false;
}
void Menu::cancel(){open=false;}
void Menu::click(u32 encoder){
    if(encoder>=page_controls)return;
    u32 count=0;const Parameter* p=parameters(count);const u32 slot=shown[encoder];
    if(slot>=count)return;
    u32 next=slot;
    for(u32 n=1;n<count;++n)if(p[(slot+n)%count].position==encoder){next=(slot+n)%count;break;}
    if(next!=slot)shown[encoder]=next;else values[slot]=p[slot].initial;
}
}}}
