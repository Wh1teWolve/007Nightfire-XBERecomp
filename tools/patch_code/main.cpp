// patch_code <xbe name> <folder>: changes what xbe_recomp wrote there as src/common/code_patches.cpp has it
#include <cstdio>

#include "common/code_patches.h"

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    std::string why;
    if (code_patches::Apply(argv[1], argv[2], argv[2], why)) return 0;
    std::fprintf(stderr, "patch_code: %s: %s\n", argv[1], why.c_str());
    return 1;
}
