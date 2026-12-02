#pragma once
#include <stddef.h>
namespace TestIdentity {
extern size_t allocations,live,peak,fail_at,yields;
extern unsigned operation,operation_fail,operation_kind;
extern void (*yield_hook)();
void reset();
}
