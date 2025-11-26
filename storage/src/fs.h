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
#include <fcntl.h>

void listar_archivos_y_tags();
bool existe_archivo(char* file, char* tag);
char *calcular_hash_bloque(const char *path_bloque);

bool crear_archivo_en_files(uint32_t query_id, const char* fileName, const char* tagName, char** out_error_msg);
bool truncar_file_tag(uint32_t query_id, const char *fileName, const char *tagName, int nuevo_tamanio, char** out_error_msg);
bool tag_file(uint32_t query_id, const char* fileName, const char* tagOrigen, const char* tagDestino, char** out_error_msg);
bool commit_tag(uint32_t query_id, const char* fileName, const char* tag_file, char** out_error_msg);

bool escribir_file_tag(int query_id, const char* fileName, const char* tagName, int logical_block_index, const char* contenido, char** out_error_msg);
bool leer_file_tag(int query_id, const char* fileName, const char* tagName, int logical_idx, char* out_buf, size_t buf_len, char** out_error_msg);

bool eliminar_tag_completo(uint32_t query_id, const char *fileName, const char *tagName);
bool buscar_indice_fisico_libre(int *out_index);
bool estado_tag_es(const char *fileName, const char *tagName, const char *estado_esperado);
#endif 