// A passthrough owner for exercising project persistence; no contributor DSP.
#pragma once
#include <MasterFilterState.cpp>
namespace opxy { namespace platform { namespace master_processor {
bool test_master, test_second, test_reverse;
u32 test_parameter_count=1;
u32 test_row; // the rows before the first processor's, which have none
void no_reset() {
}
void no_prepare(Parameters) {
}
void no_process(i32 *, i32 *) {
}
const master::Processor test_processor = {"probe",no_reset,no_prepare,no_process};
void test_enable(u32 packet) {
    test_master = true;menu.initialized=true;
    menu.type = menu.candidate = (packet>>30)&1 ? test_row + 1 : 0;
    menu.values[0] = static_cast<i32>((packet&1023)<<21);
}
}}} // namespace opxy::platform::master_filter
const char* sdkExtensionsMasterMod(opxy::u32) { return "test.master"; }
// The table goes past the rows a build has: one of a hundred extension mods has the processor.
opxy::u32 sdkExtensionsNext(opxy::u32 n) { return n < opxy::platform::master_processor::test_row + 2 ? n + 1 : 0; }
void* sdkLoaderMemory(void* old, opxy::u32 bytes) { std::free(old); return bytes ? std::calloc(1, bytes) : nullptr; }
const opxy::platform::master_processor::Registration* sdkExtensionsMaster(opxy::u32 row) {
    using namespace opxy::platform::master_processor;
    static const Parameter p[]={{"sweep","filter",0x40000000,0,0},{"gain","gain",100,1,0},{"mix","mix",200,2,0},{"mode","mode",0,3,3},{"alt","alt",300,0,0}};
    static const Parameter other[]={{"depth","depth",1234,0,0},{"rate","rate",4321,1,0}};
    static Registration first={"probe",&test_processor,p,1,nullptr};
    static const Registration second={"second",&test_processor,other,2,nullptr};
    first.parameterCount=test_parameter_count;
    row-=test_row;
    if(!test_master || row>(test_second ? 1u : 0u))return nullptr;
    return (row==1)!=(test_reverse && test_second) ? &second : &first;
}
