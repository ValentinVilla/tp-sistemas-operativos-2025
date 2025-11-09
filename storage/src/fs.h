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

bool estado_tag_es(const char* fileName, const char* tagName, const char* estado_esperado);

// devuelve la cantidad de bytes restantes desde el bloque (FILE*) en el offset indicado
// parametros:
//  - f: FILE* que apunta a un archivo dentro de logical_blocks (ej: .../logical_blocks/000000.dat)
//  - offset: offset dentro del bloque (0 por defecto)
// retorno: >=0 bytes restantes; negativos en caso de error
int espacio_restante_desde_bloque(FILE* f, int offset);

bool crear_archivo_en_files(int query_id, const char* fileName, const char* tagName);
bool truncar_file_tag(int query_id, const char *fileName, const char *tagName, int nuevo_tamanio);
bool crear_tag(int query_id, const char* fileName, const char* tagOrigen, const char* tagDestino);

// Debug: muestra la relacion entre bloques logicos y fisicos y el bitmap
// Imprime por consola y en logs el mapping y el bitmap (vertical)
void debug_mostrar_info_bloques(void);

// Escribe un bloque lógico completo en file:tag.
// - recibe el número de bloque lógico (0-based) y un buffer con exactamente BLOCK_SIZE bytes
// - valida ESTADO != COMMITED
// - si el bloque físico apuntado por el hardlink lógico tiene otras referencias -> COW
//   (copiar físico, escribir en el nuevo físico, actualizar metadata BLOCKS y liberar bitmap si corresponde)
// - si no tiene otras referencias -> escribir directamente en el hardlink (modifica el físico)
// Retorna true si la operacion fue exitosa, false en caso de error.
bool escribir_file_tag(int query_id, const char* fileName, const char* tagName, int logical_block_index, const char* contenido);


#endif /* FS_H */