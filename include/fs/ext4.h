#pragma once

#include <misc/stdint.h>
#include <misc/stddef.h>
#include <fs/fs_types.h>
#include <mm/bcache.h>

struct super_block;
struct inode;
struct dentry;
struct file;
struct qstr;
struct file_operations;
struct inode_operations;

void ext4_init(void);

#define EXT4_MAGIC             0xEF53
#define EXT4_SUPERBLOCK_OFFSET 1024

#define EXT4_FEATURE_INCOMPAT_EXTENTS   0x0040
#define EXT4_FEATURE_INCOMPAT_FLEX_BG   0x0200

#define EXT2_S_IFMT   0xF000
#define EXT2_S_IFREG  0x8000
#define EXT2_S_IFDIR  0x4000

#define EXT4_EXTENT_MAGIC 0xF30A
#define EXT4_ROOT_INO  2

struct ext4_superblock {
	u32 s_inodes_count;
	u32 s_blocks_count_lo;
	u32 s_r_blocks_count_lo;
	u32 s_free_blocks_count_lo;
	u32 s_free_inodes_count;
	u32 s_first_data_block;
	u32 s_log_block_size;
	u32 s_log_cluster_size;
	u32 s_blocks_per_group;
	u32 s_clusters_per_group;
	u32 s_inodes_per_group;
	u32 s_mtime;
	u32 s_wtime;
	u16 s_mnt_count;
	u16 s_max_mnt_count;
	u16 s_magic;
	u16 s_state;
	u16 s_errors;
	u16 s_minor_rev_level;
	u32 s_lastcheck;
	u32 s_checkinterval;
	u32 s_creator_os;
	u32 s_rev_level;
	u16 s_def_resuid;
	u16 s_def_resgid;
	u32 s_first_ino;
	u16 s_inode_size;
	u16 s_block_group_nr;
	u32 s_feature_compat;
	u32 s_feature_incompat;
	u32 s_feature_ro_compat;
	u8  s_uuid[16];
	u8  s_volume_name[16];
	u8  s_last_mounted[64];
	u32 s_algorithm_usage_bitmap;
	u8  s_prealloc_blocks;
	u8  s_prealloc_dir_blocks;
	u16 s_reserved_gdt_blocks;
	u8  s_journal_uuid[16];
	u32 s_journal_inum;
	u32 s_journal_dev;
	u32 s_last_orphan;
	u32 s_hash_seed[4];
	u8  s_def_hash_version;
	u8  s_jnl_backup_type;
	u16 s_desc_size;
	u32 s_default_mount_opts;
	u32 s_first_meta_bg;
	u32 s_mkfs_time;
	u32 s_jnl_blocks[17];
	u32 s_blocks_count_hi;
	u32 s_r_blocks_count_hi;
	u32 s_free_blocks_count_hi;
	u16 s_min_extra_isize;
	u16 s_want_extra_isize;
	u32 s_flags;
	u16 s_raid_stride;
	u16 s_mmp_interval;
	u64 s_mmp_block;
	u32 s_raid_stripe_width;
	u8  s_log_groups_per_flex;
	u8  s_checksum_type;
	u8  s_encryption_level;
	u8  s_reserved_pad;
	u64 s_kbytes_written;
	u32 s_snapshot_inum;
	u32 s_snapshot_id;
	u64 s_snapshot_r_blocks_count;
	u32 s_snapshot_list;
	u32 s_error_count;
	u32 s_first_error_time;
	u32 s_first_error_ino;
	u64 s_first_error_block;
	u8  s_first_error_func[32];
	u32 s_first_error_line;
	u32 s_last_error_time;
	u32 s_last_error_ino;
	u32 s_last_error_line;
	u64 s_last_error_block;
	u8  s_last_error_func[32];
	u8  s_mount_opts[64];
	u32 s_usr_quota_inum;
	u32 s_grp_quota_inum;
	u32 s_overhead_blocks;
	u32 s_backup_bgs[2];
	u8  s_encrypt_algos[4];
	u8  s_encrypt_pw_salt[16];
	u32 s_lpf_ino;
	u32 s_prj_quota_inum;
	u32 s_checksum_seed;
	u8  s_reserved[98];
	u32 s_checksum;
};

struct ext4_group_desc {
	u32 bg_block_bitmap_lo;
	u32 bg_inode_bitmap_lo;
	u32 bg_inode_table_lo;
	u16 bg_free_blocks_count_lo;
	u16 bg_free_inodes_count_lo;
	u16 bg_used_dirs_count_lo;
	u16 bg_flags;
	u32 bg_exclude_bitmap_lo;
	u16 bg_block_bitmap_csum_lo;
	u16 bg_inode_bitmap_csum_lo;
	u16 bg_itable_unused_lo;
	u16 bg_checksum;
	u32 bg_block_bitmap_hi;
	u32 bg_inode_bitmap_hi;
	u32 bg_inode_table_hi;
	u16 bg_free_blocks_count_hi;
	u16 bg_free_inodes_count_hi;
	u16 bg_used_dirs_count_hi;
	u16 bg_itable_unused_hi;
	u32 bg_exclude_bitmap_hi;
	u16 bg_block_bitmap_csum_hi;
	u16 bg_inode_bitmap_csum_hi;
	u32 bg_reserved;
};

struct ext4_inode {
	u16 i_mode;
	u16 i_uid;
	u32 i_size_lo;
	u32 i_atime;
	u32 i_ctime;
	u32 i_mtime;
	u32 i_dtime;
	u16 i_gid;
	u16 i_links_count;
	u32 i_blocks_lo;
	u32 i_flags;
	u32 i_osd1;
	u32 i_block[15];
	u32 i_generation;
	u32 i_file_acl_lo;
	u32 i_size_hi;
	u32 i_obso_faddr;
	u32 i_osd2_1;
	u16 i_osd2_2;
	u16 i_extra_isize;
	u16 i_checksum_hi;
	u32 i_ctime_extra;
	u32 i_mtime_extra;
	u32 i_atime_extra;
	u32 i_crtime;
	u32 i_crtime_extra;
	u32 i_version_hi;
	u32 i_projid;
} __attribute__((packed));

struct ext4_dir_entry_2 {
	u32  inode;
	u16  rec_len;
	u8   name_len;
	u8   file_type;
	char name[];
};

struct ext4_extent_header {
	u16 eh_magic;
	u16 eh_entries;
	u16 eh_max;
	u16 eh_depth;
	u32 eh_generation;
};

struct ext4_extent {
	u32 ee_block;
	u16 ee_len;
	u16 ee_start_hi;
	u32 ee_start_lo;
};

struct ext4_extent_idx {
	u32 ei_block;
	u32 ei_leaf_lo;
	u16 ei_leaf_hi;
	u16 ei_unused;
};

struct ext4_sb_info {
	struct ext4_superblock s_es;
	u32 s_blocksize;
	u32 s_blocksize_bits;
	u32 s_inodes_per_group;
	u32 s_inode_size;
	u32 s_blocks_per_group;
	u32 s_groups_count;
	u64 s_blocks_count;
	u32 s_desc_size;
	dev_t s_dev;
};

struct ext4_inode_info {
	struct ext4_inode raw;
};

/* ── function declarations ── */

struct ext4_sb_info *ext4_create_sbi(void);
void ext4_free_sbi(struct ext4_sb_info *sbi);
int ext4_read_sb(struct super_block *sb, struct ext4_sb_info *sbi);
int ext4_read_block(dev_t dev, u32 block_size, u64 block, void *buf);
int ext4_write_block(dev_t dev, u32 block_size, u64 block, const void *buf);
int ext4_read_gdesc(struct ext4_sb_info *sbi, u32 group,
		    struct ext4_group_desc *desc);

int ext4_inode_read(struct super_block *sb, u32 ino, struct ext4_inode *raw);
int ext4_inode_write(struct super_block *sb, u32 ino,
		     const struct ext4_inode *raw);
void ext4_inode_to_vfs(struct super_block *sb, const struct ext4_inode *raw,
		       struct inode *inode);
void ext4_vfs_to_inode(const struct inode *inode, struct ext4_inode *raw);

int ext4_dir_lookup(struct inode *dir, const struct qstr *name, u32 *out_ino);
int ext4_dir_create_entry(struct inode *dir, u32 ino,
			  const char *name, int name_len, u32 mode);
int ext4_dir_delete_entry(struct inode *dir, const char *name, int name_len);

int ext4_file_get_block(struct inode *inode, u64 pos, u64 *pblock,
			u64 *max_contig);
int ext4_file_alloc_block(struct inode *inode, u64 pos, u64 *pblock);
ssize_t ext4_file_read(struct file *f, void *buf, size_t count, loff_t *pos);
ssize_t ext4_file_write(struct file *f, const void *buf, size_t count,
			loff_t *pos);
int ext4_readdir(struct file *file, void *buf, size_t count, loff_t *pos);

extern struct inode_operations ext4_dir_iops;
extern struct file_operations ext4_file_fops;
