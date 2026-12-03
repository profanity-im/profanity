#ifndef TOOLS_HTTP_DOWNLOAD_H
#define TOOLS_HTTP_DOWNLOAD_H

#include <curl/curl.h>
#include "common.h"

typedef struct prof_win_t ProfWin;

typedef struct http_download_t
{
    char* id;
    char* url;
    char* filename;
    char* directory;
    FILE* filehandle;
    curl_off_t bytes_received;
    ProfWin* window;
    int cancel;
    int last_perc;
    gboolean silent;
} HTTPDownload;

void http_file_get(HTTPDownload* download);
void http_download_start(HTTPDownload* download);
void http_download_cancel_processes(ProfWin* window);
void http_download_add_download(HTTPDownload* download);

void http_file_get(HTTPDownload* download) {};
void http_download_start(HTTPDownload* download) {};
void http_download_cancel_processes(ProfWin* window) {};
void http_download_add_download(HTTPDownload* download) {};

#endif
