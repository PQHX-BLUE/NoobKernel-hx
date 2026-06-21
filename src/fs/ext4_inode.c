/*
 * ext4_inode.c — inode read/write from disk, inode number → block group mapping.
 */
#include <fs/ext4.h>
#include <fs/inode.h>
#include <fs/super.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/log.h>
#include <misc/errno.h>

int ext4_inode_read(struct super_block *sb, u32 ino, struct ext4_inode *raw)
{
	struct ext4_sb_info *sbi = sb->s_fs_info;

	if (ino == 0 || ino > sbi->s_inodes_per_group * sbi->s_groups_count)
		return -EINVAL;

	u32 group = (ino - 1) / sbi->s_inodes_per_group;
	u32 idx = (ino - 1) % sbi->s_inodes_per_group;

	struct ext4_group_desc desc;
	int ret = ext4_read_gdesc(sbi, group, &desc);
	if (ret < 0)
		return ret;

	u64 table_lo = desc.bg_inode_table_lo |
		      ((u64)desc.bg_inode_table_hi << 32);
	u64 byte_off = (u64)idx * sbi->s_inode_size;
	u64 block = table_lo + byte_off / sbi->s_blocksize;
	u32 off = byte_off % sbi->s_blocksize;

	void *buf = kzalloc_page();
	if (!buf)
		return -ENOMEM;

	ret = ext4_read_block(sbi->s_dev, sbi->s_blocksize, block, buf);
	if (ret == 0)
		memcpy(raw, (u8 *)buf + off, sbi->s_inode_size < sizeof(*raw) ? sbi->s_inode_size : sizeof(*raw));

	kfree_page(buf);
	return ret;
}

int ext4_inode_write(struct super_block *sb, u32 ino,
		     const struct ext4_inode *raw)
{
	struct ext4_sb_info *sbi = sb->s_fs_info;

	u32 group = (ino - 1) / sbi->s_inodes_per_group;
	u32 idx = (ino - 1) % sbi->s_inodes_per_group;

	struct ext4_group_desc desc;
	int ret = ext4_read_gdesc(sbi, group, &desc);
	if (ret < 0)
		return ret;

	u64 table_lo = desc.bg_inode_table_lo |
		      ((u64)desc.bg_inode_table_hi << 32);
	u64 byte_off = (u64)idx * sbi->s_inode_size;
	u64 block = table_lo + byte_off / sbi->s_blocksize;
	u32 off = byte_off % sbi->s_blocksize;

	void *buf = kzalloc_page();
	if (!buf)
		return -ENOMEM;

	ret = ext4_read_block(sbi->s_dev, sbi->s_blocksize, block, buf);
	if (ret == 0) {
		u32 copy_sz = sbi->s_inode_size < sizeof(*raw) ? sbi->s_inode_size : sizeof(*raw);
		memcpy((u8 *)buf + off, raw, copy_sz);
		ret = ext4_write_block(sbi->s_dev, sbi->s_blocksize, block, buf);
	}

	kfree_page(buf);
	return ret;
}

void ext4_inode_to_vfs(struct super_block *sb, const struct ext4_inode *raw,
		       struct inode *inode)
{
	/* i_ino is set by the caller (ext4_lookup, ext4_create, ext4_mount) */
	inode->i_mode = raw->i_mode;
	inode->i_uid = raw->i_uid;
	inode->i_gid = raw->i_gid;
	inode->i_size = raw->i_size_lo | ((u64)raw->i_size_hi << 32);
	inode->i_blocks = raw->i_blocks_lo;
	inode->i_nlink = raw->i_links_count;
	inode->i_atime = raw->i_atime;
	inode->i_mtime = raw->i_mtime;
	inode->i_ctime = raw->i_ctime;
	inode->i_sb = sb;

	struct ext4_inode_info *ei = kzalloc(sizeof(*ei));
	if (!ei)
		return;
	ei->raw = *raw;
	inode->i_private = ei;
}

void ext4_vfs_to_inode(const struct inode *inode, struct ext4_inode *raw)
{
	raw->i_mode = inode->i_mode;
	raw->i_uid = inode->i_uid;
	raw->i_gid = inode->i_gid;
	raw->i_size_lo = (u32)(inode->i_size & 0xFFFFFFFFULL);
	raw->i_size_hi = (u32)(inode->i_size >> 32);
	raw->i_blocks_lo = (u32)(inode->i_blocks & 0xFFFFFFFFULL);
	raw->i_links_count = inode->i_nlink;
	raw->i_atime = inode->i_atime;
	raw->i_mtime = inode->i_mtime;
	raw->i_ctime = inode->i_ctime;
}
