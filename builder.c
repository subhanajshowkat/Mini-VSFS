// Build: gcc -O2 -std=c17 -Wall -Wextra mkfs_minivsfs.c -o mkfs_builder
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>
#include <errno.h>
#include <time.h>
#include <assert.h>

#define BS 4096u               // block size
#define INODE_SIZE 128u
#define ROOT_INO 1u

uint64_t g_random_seed = 0; // This should be replaced by seed value from the CLI.

// below contains some basic structures you need for your project
// you are free to create more structures as you require

#pragma pack(push, 1)
typedef struct {
    // CREATE YOUR SUPERBLOCK HERE
    uint32_t magic;             
    uint32_t version;           
    uint32_t block_size;        
    uint64_t total_blocks;       
    uint64_t inode_count;       
    uint64_t inode_bitmap_start; 
    uint64_t inode_bitmap_blocks;
    uint64_t data_bitmap_start;  
    uint64_t data_bitmap_blocks; 
    uint64_t inode_table_start;  
    uint64_t inode_table_blocks; 
    uint64_t data_region_start;  
    uint64_t data_region_blocks; 
    uint64_t root_inode;        
    uint64_t mtime_epoch;       
    uint32_t flags;              
    // ALL OTHER FIELDS SHOULD BE ABOVE THIS
    uint32_t checksum;            
} superblock_t;
#pragma pack(pop)
_Static_assert(sizeof(superblock_t) == 116, "superblock must fit in one block\n");

#pragma pack(push,1)
typedef struct {
    // CREATE YOUR INODE HERE
    uint16_t mode;               
    uint16_t links;           
    uint32_t uid;          
    uint32_t gid;             
    uint64_t size_bytes;      
    uint64_t atime;          
    uint64_t mtime;         
    uint64_t ctime;           
    uint32_t direct[12];      
    uint32_t reserved_0;       
    uint32_t reserved_1;      
    uint32_t reserved_2;       
    uint32_t proj_id;           
    uint32_t uid16_gid16;      
    uint64_t xattr_ptr;        
    // ALL OTHER FIELDS SHOULD BE ABOVE THIS
    uint64_t inode_crc;  

} inode_t;
#pragma pack(pop)
_Static_assert(sizeof(inode_t)==INODE_SIZE, "inode size mismatch\n");

#pragma pack(push,1)
typedef struct {
    // CREATE YOUR DIRECTORY ENTRY STRUCTURE HERE
    uint32_t inode_no;         
    uint8_t  type;              
    char     name[58];           

    uint8_t  checksum; // XOR of bytes 0..62
} dirent64_t;
#pragma pack(pop)
_Static_assert(sizeof(dirent64_t)==64, "dirent size mismatch\n");


// ==========================DO NOT CHANGE THIS PORTION=========================
// These functions are there for your help. You should refer to the specifications to see how you can use them.
// ====================================CRC32====================================
uint32_t CRC32_TAB[256];
void crc32_init(void){
    for (uint32_t i=0;i<256;i++){
        uint32_t c=i;
        for(int j=0;j<8;j++) c = (c&1)?(0xEDB88320u^(c>>1)):(c>>1);
        CRC32_TAB[i]=c;
    }
}
uint32_t crc32(const void* data, size_t n){
    const uint8_t* p=(const uint8_t*)data; uint32_t c=0xFFFFFFFFu;
    for(size_t i=0;i<n;i++) c = CRC32_TAB[(c^p[i])&0xFF] ^ (c>>8);
    return c ^ 0xFFFFFFFFu;
}
// ====================================CRC32====================================

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
static uint32_t superblock_crc_finalize(superblock_t *sb) {
    sb->checksum = 0;
    uint32_t s = crc32((void *) sb, BS - 4);
    sb->checksum = s;
    return s;
}

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
void inode_crc_finalize(inode_t* ino){
    uint8_t tmp[INODE_SIZE]; memcpy(tmp, ino, INODE_SIZE);
    // zero crc area before computing
    memset(&tmp[120], 0, 8);
    uint32_t c = crc32(tmp, 120);
    ino->inode_crc = (uint64_t)c; // low 4 bytes carry the crc
}

// WARNING: CALL THIS ONLY AFTER ALL OTHER SUPERBLOCK ELEMENTS HAVE BEEN FINALIZED
void dirent_checksum_finalize(dirent64_t* de) {
    const uint8_t* p = (const uint8_t*)de;
    uint8_t x = 0;
    for (int i = 0; i < 63; i++) x ^= p[i];   // covers ino(4) + type(1) + name(58)
    de->checksum = x;
}
//////////////////////////////////main function////////////////////////////////////////////////////

int main(int argc, char *argv[]) {
    crc32_init();
    // WRITE YOUR DRIVER CODE HERE
    
    // PARSE YOUR CLI PARAMETERS
    const char* out_image = NULL;  
    uint64_t size_kib = 0;        
    uint64_t inode_count = 0;     
    
    for (int i=1; i<argc; i++){
        if (!strcmp(argv[i], "--image") && i+1<argc) out_image = argv[++i]; 
        else if (!strcmp(argv[i], "--size-kib") && i+1<argc) size_kib = (uint64_t)strtoull(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--inodes") && i+1<argc) inode_count = (uint64_t)strtoull(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--seed") && i+1<argc) g_random_seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        else { fprintf(stderr, "Unknown/Bad arg: %s", argv[i]); return 1; }
    }
    if (!out_image){ fprintf(stderr, "Usage: --image out.img --size-kib N --inodes M\n"); return 1; }
    if (size_kib < 180 || size_kib > 4096 || (size_kib % 4)!=0){ fprintf(stderr, "--size-kib must be 180..4096 and divisible by 4\n"); return 1; }
    if (inode_count < 128 || inode_count > 512){ fprintf(stderr, "--inodes must be 128..512\n"); return 1; }
    
    //value add to variable
    uint64_t total_blocks = (size_kib * 1024u) / BS;
    uint64_t ipb = BS / INODE_SIZE;   
    uint64_t inode_table_blocks = (inode_count + ipb - 1u) / ipb; 
    uint64_t inode_bitmap_start = 1u;                
    uint64_t inode_bitmap_blocks = 1u;             
    uint64_t data_bitmap_start  = inode_bitmap_start + inode_bitmap_blocks;
    uint64_t data_bitmap_blocks = 1u;                 
    uint64_t inode_table_start  = data_bitmap_start + data_bitmap_blocks;  
    uint64_t data_region_start  = inode_table_start + inode_table_blocks;  

    uint64_t meta_blocks = 1u /*super*/ + inode_bitmap_blocks + data_bitmap_blocks + inode_table_blocks;
    if (meta_blocks >= total_blocks){ fprintf(stderr, "Image too small: no room for data region\n"); return 1; }
    uint64_t data_region_blocks = total_blocks - meta_blocks;

    size_t img_bytes = (size_t)total_blocks * BS;
    uint8_t* img = (uint8_t*)calloc(1, img_bytes);
    if (!img){ perror("calloc"); return 1; }

    // Fill SUPERBLOCK
    superblock_t* sb = (superblock_t*)(img + (size_t)0 * BS);
    memset(sb, 0, sizeof(*sb));
    sb->magic = 0x4D565346u;      // 'MVSF'
    sb->version = 1u;
    sb->block_size = BS;
    sb->total_blocks = total_blocks;
    sb->inode_count = inode_count;

    sb->inode_bitmap_start  = inode_bitmap_start;
    sb->inode_bitmap_blocks = inode_bitmap_blocks;
    sb->data_bitmap_start   = data_bitmap_start;
    sb->data_bitmap_blocks  = data_bitmap_blocks;
    sb->inode_table_start   = inode_table_start;
    sb->inode_table_blocks  = inode_table_blocks;
    sb->data_region_start   = data_region_start;
    sb->data_region_blocks  = data_region_blocks;

    sb->root_inode  = ROOT_INO;   // 1 (1-indexed)
    sb->mtime_epoch = (uint64_t)time(NULL);
    sb->flags = 0u;

    // Bitmap
    uint8_t* ibm = img + (size_t)inode_bitmap_start * BS;
    uint8_t* dbm = img + (size_t)data_bitmap_start  * BS;

    // mark inode 1 allocated
    ibm[(ROOT_INO - 1u) >> 3] |= (uint8_t)(1u << ((ROOT_INO - 1u) & 7));
    dbm[0 >> 3]               |= (uint8_t)(1u << (0 & 7));   


    // Inode fill
    inode_t root; memset(&root, 0, sizeof(root));
    root.mode  = 040000;          
    root.links = 2;            
    root.uid = 0; root.gid = 0;
    root.size_bytes = 2 * sizeof(dirent64_t); 
    root.atime = root.mtime = root.ctime = (uint64_t)time(NULL);
    root.direct[0] = (uint32_t)data_region_start; 
    root.proj_id = 5;
    
    //inode crc finalize
    inode_crc_finalize(&root);
    {
    uint32_t idx = ROOT_INO - 1u;
    uint32_t ipb_local = BS / INODE_SIZE;                 // 32
    uint64_t blk = sb->inode_table_start + (idx / ipb_local);
    uint32_t off = (idx % ipb_local) * INODE_SIZE;
    memcpy(img + (size_t)blk * BS + off, &root, INODE_SIZE);
    }


    //Write the root directory block
    dirent64_t* ents = (dirent64_t*)(img + (size_t)data_region_start * BS);
    memset(ents, 0, BS);

    const char* names[2] = {".", ".."};
    for (int i = 0; i < 2; i++) {
	ents[i].inode_no = ROOT_INO;
	ents[i].type = 2;                 
	memset(ents[i].name, 0, 58);
	strncpy(ents[i].name, names[i], 58);
	dirent_checksum_finalize(&ents[i]);
	}

    // superblock checksum (CRC32)
    superblock_crc_finalize(sb);
    
    // THEN CREATE YOUR FILE SYSTEM WITH A ROOT DIRECTORY
    
    // THEN SAVE THE DATA INSIDE THE OUTPUT IMAGE

    FILE* f = fopen(out_image, "wb");
    if (!f){ perror("fopen output image"); free(img); return 1; }
    if (fwrite(img, 1, img_bytes, f) != img_bytes){ perror("fwrite"); fclose(f); free(img); return 1; }
    fclose(f);
    free(img);

    printf("Created %s: % " PRIu64 " blocks (%" PRIu64 " KiB), inodes=% " PRIu64 ", data blocks=% " PRIu64 " ", out_image, total_blocks, size_kib, inode_count, data_region_blocks);
    return 0;
}
