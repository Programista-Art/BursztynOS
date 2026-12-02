#include <stdint.h>
#include <stddef.h>
// Compile this TU WITHOUT trace-pc instrumentation (no recursive callbacks).
uint8_t identity_coverage[65536]{};
static uintptr_t previous=0;
extern "C" void __sanitizer_cov_trace_pc(){
    const auto pc=reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const auto current=(pc>>4)^(pc>>13);identity_coverage[(current^previous)&65535]=1;previous=current>>1;
}
void identity_coverage_reset_path(){previous=0;}
