/* Starts a WHDLoad game: C:VitaRun in the Startup-Sequence that
 * vita/whdload.cpp writes. Takes the options from the game's icon, so that
 * neither the Workbench nor other tools are needed. See make.sh. */
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

const char version[] = "$VER: VitaRun 1.0 (13.12.2026)";

static char drawer[256], slave[128], icon[128], data[128];
static char command[4096];

/* WHDLoad's options that make sense in an icon: s = text, n = number. */
static const char *const options[] = {
    "sSLAVE", "sDATA", "sCUSTOM", "sCONFIG", "sSAVEDIR", "sSAVEPATH",
    "nCUSTOM1", "nCUSTOM2", "nCUSTOM3", "nCUSTOM4", "nCUSTOM5", "nADDCHIPMEM", "nADDEXPMEM", "nMEMCONFIG", "nTIMEOUT",
    "nQUITKEY", "nRESTARTKEY", "nPRELOADSIZE", "nCONFIGDELAY", "nSPLASHDELAY", "nWRITEDELAY",
    "-BRANCHCACHE", "-BUTTONWAIT", "-CACHE", "-CHIPNOCACHE", "-DBLNTSC", "-DBLPAL", "-DCACHE", "-EXPCHIP", "-EXPLOCAL", "-EXP24BIT",
    "-FULLCHIP", "-MMU", "-NOAUTOVEC", "-NOCACHE", "-NOFILECACHE", "-NOFILTER", "-NOFLUSHMEM", "-NOMMU", "-NORESINT",
    "-NOVBRMOVE", "-NOWRITECACHE", "-NTSC", "-PAL", "-PRELOAD", "-PRELOADSMART", "-STOREBUFFER", "-SUPERSCALAR", "-WRITECACHE", 0
};

static char upper(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static ULONG at(const UBYTE *p) { return (ULONG)p[0] << 24 | (ULONG)p[1] << 16 | p[2] << 8 | p[3]; }

static void add(const char *s) {
    if (strlen(command) + strlen(s) < sizeof command - 1) strcat(command, s);
}

static void add_quoted(const char *s) {
    char c[3];
    add("\"");
    for (; *s; s++) {
        int n = 0;
        if (*s == '"' || *s == '*') c[n++] = '*';
        c[n++] = *s;
        c[n] = 0;
        add(c);
    }
    add("\"");
}

/* Number in an icon: decimal, or hexadecimal after "$" or "0x". */
static void add_number(const char *s) {
    ULONG v = 0;
    char d[12];
    int i = 11, hex = *s == '$' || (s[0] == '0' && upper(s[1]) == 'X');
    if (!hex && *s == '-') { add("-"); s++; }
    if (hex) s += *s == '$' ? 1 : 2;
    for (;; s++) {
        int x = *s >= '0' && *s <= '9' ? *s - '0' : hex && upper(*s) >= 'A' && upper(*s) <= 'F' ? upper(*s) - 'A' + 10 : -1;
        if (x < 0) break;
        v = v * (hex ? 16 : 10) + x;
    }
    d[i] = 0;
    do { d[--i] = '0' + v % 10; v /= 10; } while (v);
    add(d + i);
}

static int have_slave, have_data;

static void tool_type(const char *t) {
    int i, n;
    for (i = 0; options[i]; i++) {
        const char *name = options[i] + 1;
        n = strlen(name);
        {
            int k = 0;
            while (k < n && upper(t[k]) == name[k]) k++;
            if (k < n || (t[n] && t[n] != '=')) continue;
        }
        if (options[i][0] == '-') {
            add(" ");
            add(name);
        } else if (t[n] == '=' && t[n + 1]) {
            if (i == 0) have_slave = 1;
            if (i == 1) have_data = 1;
            add(" ");
            add(name);
            add("=");
            if (options[i][0] == 's') add_quoted(t + n + 1);
            else add_number(t + n + 1);
        }
        return;
    }
}

/* The tool types stand at the end of an .info file, behind images and tool. */
static void read_icon(void) {
    BPTR f;
    LONG size, pos = 78;
    UBYTE *b;
    int i;
    strcpy(command, "");
    strncat(icon, ".info", sizeof icon - strlen(icon) - 1);
    f = Open(icon, MODE_OLDFILE);
    if (!f) return;
    Seek(f, 0, OFFSET_END);
    size = Seek(f, 0, OFFSET_BEGINNING);
    b = size > 78 ? AllocVec(size + 1, MEMF_ANY | MEMF_CLEAR) : 0;
    if (b && Read(f, b, size) == size && b[0] == 0xE3 && b[1] == 0x10) {
        if (at(b + 66)) pos += 56;                        /* DrawerData */
        for (i = 0; i < 2 && pos + 20 <= size; i++) {
            if (!at(b + (i ? 26 : 22))) continue;         /* GadgetRender, SelectRender */
            {
                const ULONG w = b[pos + 4] << 8 | b[pos + 5], h = b[pos + 6] << 8 | b[pos + 7], d = b[pos + 8] << 8 | b[pos + 9];
                const ULONG pixels = at(b + pos + 10);
                pos += 20;
                if (pixels) pos += (w + 15) / 16 * 2 * h * d;
            }
        }
        if (at(b + 50) && pos + 4 <= size) pos += 4 + at(b + pos);  /* DefaultTool */
        if (at(b + 54) && pos + 4 <= size) {
            LONG n = at(b + pos) / 4 - 1;
            pos += 4;
            while (n-- > 0 && pos + 4 <= size) {
                const LONG len = at(b + pos);
                pos += 4;
                if (len <= 0 || pos + len > size) break;
                {
                    const UBYTE last = b[pos + len - 1];
                    b[pos + len - 1] = 0;
                    tool_type((char *)b + pos);
                    b[pos + len - 1] = last;
                }
                pos += len;
            }
        }
    }
    if (b) FreeVec(b);
    Close(f);
}

static void line(BPTR f, char *to, int size) {
    char *e;
    *to = 0;
    if (!FGets(f, to, size - 1)) return;
    for (e = to; *e && *e != '\n' && *e != '\r'; e++);
    *e = 0;
}

static void assign(const char *name, const char *dir) {
    BPTR l = Lock(dir, ACCESS_READ);
    if (!l) {
        l = CreateDir(dir);
        if (!l) return;
        UnLock(l);  /* CreateDir's lock is exclusive */
        l = Lock(dir, ACCESS_READ);
    }
    if (l && !AssignLock(name, l)) UnLock(l);
}

int main(void) {
    static char options_found[sizeof command];
    BPTR f, l;
    LONG rc;

    if (((struct Library *)DOSBase)->lib_Version < 36) return 20;
    assign("T", "RAM:T");
    assign("ENV", "RAM:ENV");
    f = Open("S:VitaRun.txt", MODE_OLDFILE);
    if (!f) return 20;
    line(f, drawer, sizeof drawer);
    line(f, slave, sizeof slave);
    line(f, icon, sizeof icon);
    line(f, data, sizeof data);
    Close(f);

    l = Lock(drawer, ACCESS_READ);
    if (l) l = CurrentDir(l);
    if (icon[0]) read_icon();
    strcpy(options_found, command);
    strcpy(command, "C:WHDLoad");
    if (!have_slave) {
        add(" SLAVE=");
        add_quoted(slave);
    }
    if (!have_data && data[0]) {
        add(" DATA=");
        add_quoted(data);
    }
    if (!icon[0]) add(" PRELOAD");
    add(options_found);
    add("\n");

    rc = SystemTags((CONST_STRPTR)command, NP_StackSize, 16384, TAG_DONE);
    if (rc == -1 || (rc >= 10 && rc < 100)) {
        PutStr("\n\nWHDLoad error, see above. Command:\n");
        PutStr(command);
        PutStr("\nLeave with SELECT + START.\n");
        Delay(50 * 60 * 10);
    }
    f = Open("WHDSaves:vita-end", MODE_NEWFILE);  /* vita/main.cpp waits for it */
    if (f) {
        FPuts(f, "end\n");
        Close(f);
    }
    Delay(500);
    return 0;
}
