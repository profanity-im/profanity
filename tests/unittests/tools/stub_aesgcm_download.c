#ifndef TOOLS_AESGCM_DOWNLOAD_H
#define TOOLS_AESGCM_DOWNLOAD_H

#include <stdlib.h>

typedef struct prof_win_t ProfWin;
typedef struct http_download_t HTTPDownload;

typedef struct aesgcm_download_t
{
    char* id;
    char* url;
    char* filename;
    ProfWin* window;
    HTTPDownload* http_dl;
} AESGCMDownload;

void
aesgcm_download_start(AESGCMDownload* download)
{
}

void
aesgcm_download_add_download(AESGCMDownload* download)
{
}

#endif
