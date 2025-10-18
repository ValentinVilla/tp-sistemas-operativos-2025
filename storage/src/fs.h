#ifndef FS_H
#define FS_H

#include <sys/types.h>
#include <stdio.h>
#include <stddef.h>
#include <stdbool.h>
#include <errno.h>
#include <sys/stat.h>
#include <dirent.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include "storage.h" //para el punto_montaje
#include <math.h>
#include "utils/utils.h" 

void listar_archivos_y_tags();
bool existe_archivo(char* file, char* tag);

bool crear_archivo_en_files(const char* fileName, const char* tagName, const char* hardlinkName) ;

bool truncar_file_tag(const char *fileName, const char *tagName, int nuevo_tamanio);

#endif /* FS_H */