#ifndef MEMORIA_INTERNA_H_
#define MEMORIA_INTERNA_H_

#include <stdint.h>
#include <stdbool.h>
#include <commons/collections/list.h>
#include <pthread.h>
#include "gestor_worker.h"   

#include <commons/string.h>
#include <unistd.h> // usleep
#include <sys/time.h>   //Usada para el gettimeofday en : static uint64_t timestamp_now()

// Estructura para cada página cargada en memoria
typedef struct {
    int numero_pagina;      // Nro de página lógica (0, 1, 2...)
    int marco;              // Nro de marco físico donde está cargada
    bool modificado;        
    bool uso;               
    uint64_t timestamp;     // Para LRU
} pagina_t;


typedef struct {
    char* file_tag;         // Identificador "MATERIAS:BASE"
    t_list* tabla_paginas;  // Lista de pagina_t*
} archivo_en_memoria_t;


// GLOBALES de memoria
extern void* memoria_interna;
extern int cant_marcos;
extern t_list* lista_archivos;  // Lista de archivo_en_memoria_t*
extern pagina_t** vector_de_marcos;

// Inicialización
void memoria_inicializar();
void memoria_destruir();

// Acceso
bool memoria_escribir(uint32_t query_id, const char* file_tag, int direccion, const char* valor);
char* memoria_leer(uint32_t query_id, const char* file_tag, int direccion, int tamanio);

// Mantenimiento
bool flush_file(const char* file_tag, uint32_t query_id, char** out_error_msg);
void flush_todas_las_paginas(uint32_t query_id);  // Flush de TODAS las páginas modificadas
void liberar_paginas_file(const char* file_tag, uint32_t query_id);

#endif