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
#include "storage.h"
#include <commons/crypto.h>
#include <sys/mman.h>

void listar_archivos_y_tags();
bool existe_archivo(char* file, char* tag);
char *calcular_hash_bloque(const char *path_bloque);

bool crear_archivo_en_files(uint32_t query_id, const char* fileName, const char* tagName);
bool truncar_file_tag(uint32_t query_id, const char *fileName, const char *tagName, int nuevo_tamanio);
bool tag_file(uint32_t query_id, const char* fileName, const char* tagOrigen, const char* tagDestino);
bool commit_tag(uint32_t query_id, const char* fileName, const char* tag_file);


#endif 