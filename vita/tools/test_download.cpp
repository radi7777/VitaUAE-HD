// Checks ../download.cpp on a computer, needs internet access. In vita/:
//   mkdir /tmp/d && (cd /tmp/d && cc -c -O1 -DMBEDTLS_CONFIG_FILE='"download_tls.h"' -I$OLDPWD -I$OLDPWD/mbedtls/include $OLDPWD/mbedtls/library/*.c)
//   c++ -std=c++11 -DMBEDTLS_CONFIG_FILE='"download_tls.h"' -I. -Imbedtls/include -o /tmp/d/t tools/test_download.cpp download.cpp /tmp/d/*.o
//   /tmp/d/t certs/cacert.pem https://... file
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "../download.h"

const char *ca_list, *ca_list_end;
const char *tr(const char *s) { return s; }
std::string tr(const std::string &s) { return s; }

static double stop_at = -1, last;
static bool progress(double done, double) {
    last = done;
    return stop_at < 0 || done < stop_at;
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    static std::string list;
    if (FILE *f = fopen(argv[1], "rb")) {
        for (int c; (c = fgetc(f)) != EOF;) list += (char)c;
        fclose(f);
    }
    ca_list = list.c_str();
    ca_list_end = ca_list + list.size();
    if (argc > 4) stop_at = atof(argv[4]);  // the user cancels after so many bytes
    const std::string error = download(argv[2], argv[3], progress);
    printf("%s\n", error.empty() ? "ok" : error.c_str());
    return !error.empty();
}
