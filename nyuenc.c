#include <stdio.h>
#include <stdlib.h>

struct encoded {
    char* data;
    size_t len; 
};

struct encoded run_length_encoding(const char* str, size_t len) {
    if (len == 0) return (struct encoded){ .data = NULL, .len = 0 };

    // Initialized the return value
    struct encoded rtn;
    // The size of encoded data will not exceed two times the original one
    rtn.data = malloc(sizeof(char) * len * 2); 
    if (rtn.data == NULL) return (struct encoded){ .data = NULL, .len = 0 };
    
    // Iterate over the string, and construct the encoded data
    unsigned char ptr = str[0];
    size_t cnt = 0;
    size_t ii = 0;
    for (size_t i = 0; i < len; ++i) {
        if ((unsigned char) str[i] == ptr) ++cnt;
        else {
            rtn.data[ii] = ptr;
            rtn.data[ii+1] = (unsigned char) cnt;
            ii = ii + 2;

            ptr = (unsigned char) str[i];
            cnt = 1;
        }
    }

    // Tail case
    rtn.data[ii] = ptr;
    rtn.data[ii+1] = (unsigned char) cnt;

    rtn.len = ii + 2;

    return rtn;
}

int main() {
    
}