/* Unpacks the game's archive files: "KXC" files of "EDL" chunks. The unpacking code is the game's own, taken from the
 * user's default.xbe by game_icons.py (code.bin, data.bin, relocs.bin in the folder named first) and run here as it
 * is, in a 32-bit process. The list file names one file to unpack a line: archive, offset, output.
 *
 *     edl.exe <blob folder> <list file>
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CODE_VA 0xD3A30u
#define DATA_VA 0x18C000u
typedef int(__cdecl* SizeFn)(const void*);
typedef int(__cdecl* UnpackFn)(void*, const void*);

static unsigned char* ReadAll(const char* path, long* n) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* b = (unsigned char*)malloc(*n ? *n : 1);
    if (fread(b, 1, *n, f) != (size_t)*n) exit(1);
    fclose(f);
    return b;
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    char path[MAX_PATH];
    long code_n, data_n, reloc_n;
    snprintf(path, sizeof path, "%s/code.bin", argv[1]);
    unsigned char* code_file = ReadAll(path, &code_n);
    snprintf(path, sizeof path, "%s/data.bin", argv[1]);
    unsigned char* data = ReadAll(path, &data_n);
    snprintf(path, sizeof path, "%s/relocs.bin", argv[1]);
    unsigned* relocs = (unsigned*)ReadAll(path, &reloc_n);
    unsigned char* code = (unsigned char*)VirtualAlloc(0, code_n, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(code, code_file, code_n);
    unsigned delta = (unsigned)(size_t)data - DATA_VA;  // the code's tables now live in data
    for (long i = 0; i < reloc_n / 4; i++) *(unsigned*)(code + relocs[i]) += delta;
    SizeFn packed = (SizeFn)(code + 0xD4B80 - CODE_VA);
    SizeFn unpacked = (SizeFn)(code + 0xD4B40 - CODE_VA);
    UnpackFn unpack = (UnpackFn)(code + 0xD4BC0 - CODE_VA);

    FILE* list = fopen(argv[2], "r");
    if (!list) return 1;
    char in[MAX_PATH], out[MAX_PATH], current[MAX_PATH] = "";
    unsigned long offset;
    unsigned char* archive = NULL;
    long archive_n = 0;
    while (fscanf(list, "%259s %lu %259s", in, &offset, out) == 3) {
        if (strcmp(in, current)) {
            free(archive);
            archive = ReadAll(in, &archive_n);
            strcpy(current, in);
        }
        if (offset + 8 > (unsigned long)archive_n) continue;
        const unsigned char* s = archive + offset;
        if (*(const unsigned*)s != 0x0443584Bu) continue;  // "KXC" 4
        int chunks = ((const int*)s)[1];
        long total = 0;
        const unsigned char* q = s + 8;
        for (int i = 0; i < chunks; i++) {
            total += unpacked(q);
            q += packed(q);
        }
        unsigned char* o = (unsigned char*)malloc(total + 16);
        unsigned char* w = o;
        int ok = 1;
        q = s + 8;
        for (int i = 0; i < chunks; i++) {
            int a = unpacked(q), b = packed(q);
            if (!unpack(w, q)) ok = 0;
            w += a;
            q += b;
        }
        FILE* f = fopen(out, "wb");
        if (f) {
            fwrite(o, 1, total, f);
            fclose(f);
        }
        free(o);
        printf("%s %ld %d\n", out, total, ok);
    }
    return 0;
}
