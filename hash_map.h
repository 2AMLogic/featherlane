#ifndef HASH_MAP_H_
#define HASH_MAP_H_

typedef struct {
	uint64_t hash;
	uint64_t value;
} IntHashMapEntry;

typedef struct {
	IntHashMapEntry* entries;
	uint32_t count;
	uint32_t capacity;
} IntHashMap;

void map_allocate(IntHashMap* map);
void map_free(IntHashMap* map);
void map_insert(IntHashMap* map, const char* key, uint64_t value);
void map_set(IntHashMap* map, const char* key, uint64_t new_value);
uint64_t map_lookup(IntHashMap* map, const char* key);
uint8_t map_contains(IntHashMap* map, const char* key, uint64_t* value);
void map_debug_print(IntHashMap* map);
uint64_t map_hash_function(const char* in, const char meta);

#endif
