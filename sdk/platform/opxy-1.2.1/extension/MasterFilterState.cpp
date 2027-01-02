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
void copy(char (&to)[Saved::name_bytes], const char* from) {
    u32 n = 0;
    for (; n + 1 < sizeof to && from[n]; ++n) to[n] = from[n];
    to[n] = 0;
}
}
const Registration* registration(u32 type) {
    return type && type <= max_processors ? sdkExtensionsMaster(type - 1) : nullptr;
}
u32 first_processor() {
    for (u32 type = 1; type <= max_processors; ++type) if (registration(type)) return type;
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
/// @brief Choose the controls shown on the current MIX page.
/// @return The insert menu while M3 is visible, otherwise the M2 menu.
Menu& visible_menu() {
#ifdef OPXY_M3_ALT_OWNER
    if(insert_page)return insert_menu;
#endif
    return menu;
}
#ifdef OPXY_M3_ALT_OWNER
Menu insert_menu = {};
bool insert_page;
State pending_insert;
u32 insert_index() {
    for (u32 i = 1; i <= max_processors; ++i)
        if (const auto* entry = registration(i))
            if (same(entry->id, OPXY_M3_ALT_OWNER)) return i;
    return 0;
}
void restore_insert(const State& state) {
    insert_page=false;
    insert_menu.reset();
    insert_menu.type=insert_menu.candidate=state.type;
    for(u32 i=0;i<master_slots;++i)insert_menu.values[i]=state.values[i];
}
#endif
/// @brief Discard the saved controls awaiting a project switch.
void clear_pending() {
    pending_project = 0;
#ifdef OPXY_M3_ALT_OWNER
    pending_insert = {};
#endif
}
const Shift* shifts(u32& count, u32 type) {
    const auto* entry = registration(type);
    count = entry && entry->shift ? entry->shift_count : 0;
    return count ? entry->shift : nullptr;
}
const Shift* shifts(u32& count) { return shifts(count, menu.type ? menu.type : first_processor()); }
u32 Menu::choice(u32 control) const {
    u32 count = 0;
    const Shift* row = shifts(count, type);
    return control < count ? shift_choice(values[parameter_slots + control], row[control].choices) : 0;
}
/// @brief Selection observed by this update.
/// @return Computed state for this operation.
State current() {
    if (!menu.initialized) menu.reset();
    State state = {}; state.type = menu.type;
    for (u32 i=0;i<master_slots;++i) state.values[i]=menu.values[i];
    return state;
}
/// @brief Resolve defaults for master-bus processing.
/// @param type Firmware type discriminator.
/// @return Computed state for this operation.
State defaults(u32 type) {
    State state = {}; state.type = registration(type) ? type : 0;
    u32 count=0; const Parameter* p=parameters(count,state.type ? state.type : first_processor());
    for(u32 i=0;i<count;++i)state.values[i]=p[i].initial;
    const Shift* row = shifts(count, state.type ? state.type : first_processor());
    for (u32 i = 0; i < count; ++i) state.values[parameter_slots + i] = row[i].initial;
    return state;
}
/// @brief Keep a project's choice until stock switches to the project.
/// @param project Current project binding, invalidated on project change.
/// @param saved Its companion's choice.
void loaded_state(u32 project,const Saved& saved) {pending_project=project;pending=saved;}
/// @brief Take the current project's kept choice, once the processor it names is active. The EQ's values are the
///     first processor's: they wait too, until that one has them all. A project saved before a choice named its
///     parameters (ProjectCompanion.cpp master_section) has one value, "sweep": the first parameter's, whatever its name.
/// @param state Set to the choice.
/// @return Whether there was one to take.
bool adopt(State& state) {
    if(!kept.owner[0])return false;
    u32 type=0;
    const bool eq=same(kept.owner,"eq");
    if(!eq) {
        for(u32 n=1;n<=max_processors && !type;++n)if(const auto* p=registration(n))if(same(p->id,kept.owner))type=n;
        if(!type)return false;
    }
    State found=defaults(type);
    u32 count=0;const Parameter* p=parameters(count,eq ? first_processor() : type);
    u32 length = 0;
    const Shift* row = shifts(length, eq ? first_processor() : type);
    for(u32 v=0;v<kept.count;++v) {
        u32 slot=0;
        while(slot<count && !same(p[slot].id,kept.values[v].id))++slot;
        if(slot==count && count && kept.count==1 && same(kept.values[v].id,"sweep"))slot=0;
        if(slot<count)found.values[slot]=kept.values[v].value;
        else {
            u32 i = 0;
            while (i < length && !same(row[i].id, kept.values[v].id)) ++i;
            if (i < length) {
                const u32 choices = row[i].choices;
                found.values[parameter_slots + i] = shift_word(shift_choice(kept.values[v].value, choices), choices);
            } else if (eq) return false;
        }
    }
    kept.owner[0]=0;state=found;return true;
}
/// @brief Restore state during master-bus processing.
/// @param project Current project binding, invalidated on project change.
/// @return Computed state for this operation.
State restore_state(u32 project) {
    if(project && project==pending_project)kept=pending;else kept.owner[0]=0;
#ifdef OPXY_M3_ALT_OWNER
    const u32 index = insert_index();
    restore_insert(project && project == pending_project && pending_insert.type == index
                   ? pending_insert : defaults(index));
#endif
    clear_pending();
    State state;
    if (!adopt(state)) return defaults();
#ifdef OPXY_M3_ALT_OWNER
    if (state.type && state.type == index) {
        restore_insert(state);
        return defaults();
    }
#endif
    return state;
}
/// @brief The choice to save with the current project: the kept one, else what plays now.
/// @param saved Set to it.
/// @return Whether there is one: not with no processor and nothing kept.
bool save_state(Saved& saved) {
    if(kept.owner[0]){saved=kept;return true;}
    if(!first_processor())return false;
    const State now=current();
    const Registration* const entry=registration(now.type);
    copy(saved.owner,entry ? entry->id : "eq");
    const Parameter* p=parameters(saved.count);
    for(u32 i=0;i<saved.count;++i){copy(saved.values[i].id,p[i].id);saved.values[i].value=now.values[i];}
    u32 length = 0;
    const Shift* row = shifts(length);
    for (u32 i = 0; i < length; ++i) {
        auto& item = saved.values[saved.count++];
        copy(item.id, row[i].id);
        item.value = now.values[parameter_slots + i];
    }
    return true;
}
u32 Menu::signature() const {
    u32 hash=type;
    for(u32 i=0;i<master_slots;++i)hash=(hash^static_cast<u32>(values[i]))*16777619u;
    return hash;
}
void Menu::reset() {
    initialized=true;
    for(u32 n=0;n<=max_processors;++n) {
        const State initial=defaults(n);
        for(u32 i=0;i<master_slots;++i)bank[n][i]=initial.values[i];
    }
    for(u32 i=0;i<master_slots;++i)values[i]=bank[0][i];
    for(u32 i=0;i<page_controls;++i)shown[i]=i;
    type=candidate=0;open=false;
}
void Menu::show(){if(!initialized)reset();candidate=type;open=true;}
void Menu::confirm(){
    if(open) {
        kept.owner[0]=0;
        if(type<=max_processors)for(u32 i=0;i<master_slots;++i)bank[type][i]=values[i];
        const u32 next=registration(candidate) ? candidate : 0;
        if(next!=type) {
            type=next;
            for(u32 i=0;i<master_slots;++i)values[i]=bank[type ? type : first_processor()][i];
            for(u32 i=0;i<page_controls;++i)shown[i]=i;
        }
    }
    open=false;
}
void Menu::cancel(){open=false;}
void Menu::click(u32 encoder){
    if(encoder>=page_controls)return;
    u32 count=0;const Parameter* p=parameters(count, type ? type : first_processor());const u32 slot=shown[encoder];
    if(slot>=count)return;
    u32 next=slot;
    for(u32 n=1;n<count;++n)if(p[(slot+n)%count].position==encoder){next=(slot+n)%count;break;}
    if(next!=slot)shown[encoder]=next;else values[slot]=p[slot].initial;
}
}}}
