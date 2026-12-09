// A passthrough owner for exercising project persistence; no contributor DSP.
#pragma once
#include <master_filter_state.cpp>
namespace opxy { namespace platform { namespace master_processor {
bool test_master, test_second, test_reverse, test_shift;
u32 test_parameter_count=1;
void no_reset() {
}
void no_prepare(Parameters) {
}
void no_process(i32 *, i32 *) {
}
const master::Processor test_processor = {"probe",no_reset,no_prepare,no_process};
u32 processor_count(){return test_master ? (test_second ? 2 : 1) : 0;}
Registration registration(u32 type) {
    static const Parameter p[]={{"sweep","filter",0x40000000,0,0},{"gain","gain",100,1,0},{"mix","mix",200,2,0},{"mode","mode",0,3,3},{"alt","alt",300,0,0}};
    static const Parameter second[]={{"depth","depth",1234,0,0},{"rate","rate",4321,1,0}};
    // A shift row of 6 and 8 choices, defaults 2 and 1 (master_processor.hpp Shift).
    static const char* const labels[]={"a","b","c","d","e","f","g","h"};
    static const Shift shift[]={{"tone","tone",labels,6,shift_word(2,6)},{"wave","wave",labels,8,shift_word(1,8)}};
    if(test_reverse && test_second && type)type=3-type;
    if(test_master && test_second && type==2)return {"second",&test_processor,second,2,nullptr};
    if(test_master && type==1)return {"probe",&test_processor,p,test_parameter_count,nullptr,test_shift ? shift : nullptr,test_shift ? 2u : 0u};
    return {};
}
void test_enable(u32 packet) {
    test_master = true;menu.initialized=true;
    menu.type = menu.candidate = (packet>>30)&1;
    menu.values[0] = static_cast<i32>((packet&1023)<<21);
}
}}} // namespace opxy::platform::master_filter
