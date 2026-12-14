/* Unpacks the game's archive files: "KXC" files of "EDL" chunks. The unpacking code is the game's own, taken from the
 * user's default.xbe by game_icons.py (code.bin, data.bin, relocs.bin in the folder named first) and run here as it
 * is, in a 32-bit process. The list file, in UTF-8, names one file to unpack a line, with tabs between: archive, offset,
 * output. For each it prints the offset, the size and 1, or 0 when it did not unpack. It holds nothing of the game.
 *
 *     edl.exe <blob folder> <list file>
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CODE_VA 0xD3A30u
#define DATA_VA 0x18C000u
#define LONGEST 1024 /* path */
typedef int(__cdecl* SizeFn)(const void*);
typedef int(__cdecl* UnpackFn)(void*, const void*);

static unsigned char* ReadAll(const wchar_t* path, long* n) {
    FILE* f = _wfopen(path, L"rb");
    if (!f) {
        fprintf(stderr, "cannot open %ls\n", path);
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

/* a field of a line, up to the next tab or the line's end, as wide characters; where the next one starts */
static char* Field(char* at, wchar_t* out) {
    size_t n = strcspn(at, "\t\r\n");
    int wide = MultiByteToWideChar(CP_UTF8, 0, at, (int)n, out, LONGEST - 1);
    out[wide] = 0;
    return at[n] == '\t' ? at + n + 1 : at + n;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    static wchar_t path[LONGEST];
    long code_n, data_n, reloc_n;
    _snwprintf(path, LONGEST - 1, L"%ls/code.bin", argv[1]);
    unsigned char* code_file = ReadAll(path, &code_n);
    _snwprintf(path, LONGEST - 1, L"%ls/data.bin", argv[1]);
    unsigned char* data = ReadAll(path, &data_n);
    _snwprintf(path, LONGEST - 1, L"%ls/relocs.bin", argv[1]);
    unsigned* relocs = (unsigned*)ReadAll(path, &reloc_n);
    unsigned char* code = (unsigned char*)VirtualAlloc(0, code_n, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(code, code_file, code_n);
    unsigned delta = (unsigned)(size_t)data - DATA_VA;  // the code's tables now live in data
    for (long i = 0; i < reloc_n / 4; i++) *(unsigned*)(code + relocs[i]) += delta;
    SizeFn packed = (SizeFn)(code + 0xD4B80 - CODE_VA);
    SizeFn unpacked = (SizeFn)(code + 0xD4B40 - CODE_VA);
    UnpackFn unpack = (UnpackFn)(code + 0xD4BC0 - CODE_VA);

    FILE* list = _wfopen(argv[2], L"rb");
    if (!list) return 1;
    static char line[LONGEST * 8];
    static wchar_t in[LONGEST], out[LONGEST], current[LONGEST], number[LONGEST];
    unsigned char* archive = NULL;
    long archive_n = 0;
    while (fgets(line, sizeof line, list)) {
        Field(Field(Field(line, in), number), out);
        unsigned long offset = wcstoul(number, NULL, 10);
        if (wcscmp(in, current)) {
            free(archive);
            archive = ReadAll(in, &archive_n);
            wcscpy(current, in);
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
        FILE* f = _wfopen(out, L"wb");
        if (f) {
            fwrite(o, 1, total, f);
            fclose(f);
        }
        free(o);
        printf("%lu %ld %d\n", offset, total, ok);
    }
    return 0;
}
