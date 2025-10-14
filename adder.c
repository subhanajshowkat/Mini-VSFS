#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdint.h>
#include <sys/types.h>

#define BS 4096u
#define INODE_SIZE 128u
#define ROOT_INO 1u
#define DIRECT_MAX 12
#pragma pack(push, 1)

typedef struct {
    // CREATE YOUR SUPERBLOCK HERE
    // ADD ALL FIELDS AS PROVIDED BY THE SPECIFICATION
    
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
    
    // THIS FIELD SHOULD STAY AT THE END
    // ALL OTHER FIELDS SHOULD BE ABOVE THIS
    uint32_t checksum;            // crc32(superblock[0..4091])
} superblock_t;
#pragma pack(pop)
_Static_assert(sizeof(superblock_t) == 116, "superblock must fit in one block");

#pragma pack(push,1)
typedef struct {
    // CREATE YOUR INODE HERE
    // IF CREATED CORRECTLY, THE STATIC_ASSERT ERROR SHOULD BE GONE
    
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
    
    // THIS FIELD SHOULD STAY AT THE END
    // ALL OTHER FIELDS SHOULD BE ABOVE THIS
    uint64_t inode_crc;   // low 4 bytes store crc32 of bytes [0..119]; high 4 bytes 0

} inode_t;
#pragma pack(pop)
_Static_assert(sizeof(inode_t)==INODE_SIZE, "inode size mismatch");

#pragma pack(push,1)
typedef struct {
    // CREATE YOUR DIRECTORY ENTRY STRUCTURE HERE
    // IF CREATED CORRECTLY, THE STATIC_ASSERT ERROR SHOULD BE GONE
    
    uint32_t inode_no;
    uint8_t  type;     
    char     name[58];
    
    uint8_t  checksum; // XOR of bytes 0..62
} dirent64_t;
#pragma pack(pop)
_Static_assert(sizeof(dirent64_t)==64, "dirent size mismatch");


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
    const char* in_path = NULL;
    const char* out_path = NULL;
    const char* host_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--input") && i+1 < argc)  in_path  = argv[++i];
        else if (!strcmp(argv[i], "--output") && i+1 < argc) out_path = argv[++i];
        else if (!strcmp(argv[i], "--file") && i+1 < argc)   host_path = argv[++i];
        else { fprintf(stderr, "Bad arg: %s\n", argv[i]); return 1; }
    }
    if (!in_path || !out_path || !host_path) {
        fprintf(stderr, "Usage: --input in.img --output out.img --file file.txt\n");
        return 1;
    }

    // THEN ADD THE SPECIFIED FILE TO YOUR FILE SYSTEM
    
    //read the file in memory
    FILE* f = fopen(in_path, "rb");
    if (!f) { perror("fopen input"); return 1; }
    if (fseeko(f, 0, SEEK_END) != 0) { perror("fseeko"); fclose(f); return 1; }
    off_t isz = ftello(f);
    if (isz <= 0) { fprintf(stderr, "Bad input image size\n"); fclose(f); return 1; }
    if (fseeko(f, 0, SEEK_SET) != 0) { perror("fseeko"); fclose(f); return 1; }

    uint8_t* img = (uint8_t*)malloc((size_t)isz);
    if (!img) { perror("malloc"); fclose(f); return 1; }
    if (fread(img, 1, (size_t)isz, f) != (size_t)isz) { perror("fread image"); fclose(f); free(img); return 1; }
    fclose(f);

    //superblockwork
    superblock_t* sb = (superblock_t*)(img + (size_t)0 * BS);
    if (sb->block_size != BS || sb->inode_count == 0 || sb->root_inode != ROOT_INO) {
        fprintf(stderr, "Invalid superblock\n");
        free(img);
        return 1;
    }

    //open file
    FILE* hf = fopen(host_path, "rb");
    if (!hf) { perror("fopen file"); free(img); return 1; }
    if (fseeko(hf, 0, SEEK_END) != 0) { perror("fseeko file"); fclose(hf); free(img); return 1; }
    off_t hsz = ftello(hf);
    if (hsz < 0) { fprintf(stderr, "Bad host file size\n"); fclose(hf); free(img); return 1; }
    if (fseeko(hf, 0, SEEK_SET) != 0) { perror("fseeko file"); fclose(hf); free(img); return 1; }

    //12 direct blocks 
    uint32_t need_blocks = (uint32_t)((hsz + (off_t)BS - 1) / (off_t)BS);
    if (need_blocks > 12u) {
        fprintf(stderr, "File too large: needs %u blocks, max 12\n", need_blocks);
        fclose(hf); free(img); return 1;
    }

    //bitmap
    uint8_t* ibm = img + (size_t)sb->inode_bitmap_start * BS;
    uint8_t* dbm = img + (size_t)sb->data_bitmap_start  * BS;

    //find free inode
    uint32_t new_ino = 0;
    for (uint32_t i = 0; i < sb->inode_count; i++) {
        uint8_t bit = (uint8_t)((ibm[i >> 3] >> (i & 7)) & 1u);
        if (!bit) {
            new_ino = i + 1u;
            ibm[i >> 3] |= (uint8_t)(1u << (i & 7));  /* mark allocated */
            break;
        }
    }
    if (new_ino == 0) {
        fprintf(stderr, "No free inode available\n");
        fclose(hf); free(img); return 1;
    }

    //allocate free data block
    uint32_t direct[12]; memset(direct, 0, sizeof(direct));
    uint32_t allocated = 0;

    for (uint32_t i = 0; i < sb->data_region_blocks && allocated < need_blocks; i++) {
        uint8_t bit = (uint8_t)((dbm[i >> 3] >> (i & 7)) & 1u);
        if (!bit) {
            
            dbm[i >> 3] |= (uint8_t)(1u << (i & 7));

      
            uint32_t abs_blk = (uint32_t)(sb->data_region_start + i);
            direct[allocated] = abs_blk;

          
            size_t to_copy = (allocated == need_blocks - 1)
                            ? (size_t)(hsz - (off_t)allocated * BS)
                            : (size_t)BS;

            uint8_t* dst = img + (size_t)abs_blk * BS;
            memset(dst, 0, BS);  
            if (to_copy > 0) {
                if (fread(dst, 1, to_copy, hf) != to_copy) {
                    perror("fread host");
                    fclose(hf); free(img); return 1;
                }
            }
            allocated++;
        }
    }
    fclose(hf);

    if (allocated < need_blocks) {
        fprintf(stderr, "Not enough free data blocks\n");
        free(img); return 1;
    }

    //inode buuild for new file
    inode_t node; memset(&node, 0, sizeof(node));
    node.mode  = 0100000; 
    node.links = 1;
    node.uid = 0; node.gid = 0;
    node.size_bytes = (uint64_t)hsz;
    node.atime = node.mtime = node.ctime = (uint64_t)time(NULL);
    for (uint32_t i = 0; i < need_blocks; i++) node.direct[i] = direct[i];
    node.proj_id = 5;
    inode_crc_finalize(&node);

    //write into indoe table
    uint32_t ipb = (uint32_t)(BS / INODE_SIZE);
    uint32_t idx = new_ino - 1u;
    uint64_t ino_blk = sb->inode_table_start + (idx / ipb);
    uint32_t ino_off = (idx % ipb) * INODE_SIZE;
    memcpy(img + (size_t)ino_blk * BS + ino_off, &node, INODE_SIZE);

    //read root and appende into datablocks
    uint32_t root_idx = ROOT_INO - 1u;
    uint64_t root_blk = sb->inode_table_start + (root_idx / ipb);
    uint32_t root_off = (root_idx % ipb) * INODE_SIZE;

    inode_t root; memcpy(&root, img + (size_t)root_blk * BS + root_off, INODE_SIZE);

    uint32_t dir_blk = root.direct[0];
    dirent64_t* ents = (dirent64_t*)(img + (size_t)dir_blk * BS);

   
	

    //derive filenmae from host
    const char* base = host_path;
    const char* slash = strrchr(host_path, '/');
#ifdef _WIN32
    const char* bslash = strrchr(host_path, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
#endif
    if (slash) base = slash + 1;

    size_t name_len = strlen(base);
    if (name_len > 58) { fprintf(stderr, "Filename too long (>58)\n"); free(img); return 1; }
    
     //find free space
    int max_entries = (int)(BS / sizeof(dirent64_t));
    int slot = -1;
    
    //same file twice check
	for (int i = 0; i < max_entries; i++) {
		if (ents[i].inode_no != 0) {
		    if (strncmp(ents[i].name, base, 58) == 0) {
		        fprintf(stderr, "Error: file already exists in root directory\n");
		        free(img);
		        return 1;
		    }
		} else {
		    if (slot == -1) {
		        slot = i;
		    }
		}
	}
	//noe free slot
	if (slot < 0) {
		fprintf(stderr, "Root directory is full\n");
		free(img);
		return 1;
	}

    

    //dataentry
    ents[slot].inode_no = new_ino;
    ents[slot].type = 1; 
    memset(ents[slot].name, 0, 58);
    memcpy(ents[slot].name, base, name_len);
    dirent_checksum_finalize(&ents[slot]);

   //update data entry and write to inode back
    root.mtime = (uint64_t)time(NULL);
    inode_crc_finalize(&root);
    memcpy(img + (size_t)root_blk * BS + root_off, &root, INODE_SIZE);

    //update superblock time
    sb->mtime_epoch = (uint64_t)time(NULL);
    superblock_crc_finalize(sb);


    // UPDATE THE .IMG FILE ON DISK
    FILE* of = fopen(out_path, "wb");
    if (!of) { perror("fopen output"); free(img); return 1; }
    if (fwrite(img, 1, (size_t)isz, of) != (size_t)isz) { perror("fwrite output"); fclose(of); free(img); return 1; }
    fclose(of);
    free(img);

    printf("Added %s as inode %u using %u block(s)\n", base, new_ino, need_blocks);
    return 0;

}
