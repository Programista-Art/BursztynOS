#include <stdlib.h>
void* identity_test_calloc(size_t n, size_t s){return calloc(n,s);}
void identity_test_free(void* p){free(p);}
