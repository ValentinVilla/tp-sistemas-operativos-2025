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

bool estado_tag_es(const char* fileName, const char* tagName, const char* estado_esperado);

// busca el bloque logico correspondiente a una direccion base dentro de un file:tag
// parametros:
//  - fileName: nombre del file
//  - tagName: nombre del tag
//  - direccionBase: direccion en bytes dentro del file (desde 0)
//  - contenido: puntero a datos (por ahora no se usa, incluido por compatibilidad)
//  - punteroArchivo: salida, apunta a un FILE* ya posicionado en el offset dentro del bloque
//  - offset: salida, offset en bytes dentro del bloque donde empezar a escribir
// retorna: 0 si ok, negativo si error (ver comentarios en implementacion)
int buscar_bloque_por_direccion(const char* fileName, const char* tagName, size_t direccionBase, const char* contenido, FILE** punteroArchivo, int* offset);
// devuelve la cantidad de bytes restantes desde el bloque (FILE*) en el offset indicado
// parametros:
//  - f: FILE* que apunta a un archivo dentro de logical_blocks (ej: .../logical_blocks/000000.dat)
//  - offset: offset dentro del bloque (0 por defecto)
// retorno: >=0 bytes restantes; negativos en caso de error
int espacio_restante_desde_bloque(FILE* f, int offset);

bool crear_archivo_en_files(uint32_t query_id, const char* fileName, const char* tagName);
bool truncar_file_tag(uint32_t query_id, const char *fileName, const char *tagName, int nuevo_tamanio);
bool tag_file(uint32_t query_id, const char* fileName, const char* tagOrigen, const char* tagDestino);
bool commit_tag(uint32_t query_id, const char* fileName, const char* tag_file);

// Debug: muestra la relacion entre bloques logicos y fisicos y el bitmap
// Imprime por consola y en logs el mapping y el bitmap (vertical)
void debug_mostrar_info_bloques(void);

// Escribe contenido en file:tag a partir de direccionBase.
// - valida ESTADO != COMMITED
// - verifica espacio restante con espacio_restante_desde_bloque
// - copiar el archivo y escribirlo en otro bloque si el bloque fisico esta referenciado por otros hardlinks
// Retorna true si la operacion fue exitosa, false en caso de error.
bool escribir_file_tag(int query_id, const char* fileName, const char* tagName, size_t direccionBase, const char* contenido, size_t contenido_len);
#endif 