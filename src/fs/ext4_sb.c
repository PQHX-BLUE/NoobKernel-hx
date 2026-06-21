/*
 * ext4_sb.c — superblock read, group descriptor access, block I/O helpers.
 */
#include <fs/ext4.h>
#include <fs/super.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/log.h>
#include <misc/errno.h>
#include <hal/blk.h>
#include <hal/uart.h>

int ext4_read_sb(struct super_block *sb, struct ext4_sb_info *sbi)
{
	infof("ext4_read_sb: bread sector=%d...",
	      EXT4_SUPERBLOCK_OFFSET / BLOCK_SIZE);
	uart_out_flush();
	struct buf *b = bread(sb->s_dev, EXT4_SUPERBLOCK_OFFSET / BLOCK_SIZE);
	if (!b)
		return -EIO;

	memcpy(&sbi->s_es, b->data,
	       sizeof(sbi->s_es) < BLOCK_SIZE ? sizeof(sbi->s_es) : BLOCK_SIZE);
	brelse(b);

	if (sbi->s_es.s_magic != EXT4_MAGIC) {
		errorf("ext4: bad magic %x", sbi->s_es.s_magic);
		return -EINVAL;
	}

	sbi->s_blocksize_bits = 10 + sbi->s_es.s_log_block_size;
	sbi->s_blocksize = 1U << sbi->s_blocksize_bits;
	sbi->s_inodes_per_group = sbi->s_es.s_inodes_per_group;
	sbi->s_inode_size = sbi->s_es.s_inode_size ? sbi->s_es.s_inode_size : 128;
	sbi->s_blocks_per_group = sbi->s_es.s_blocks_per_group;
	sbi->s_desc_size = sbi->s_es.s_desc_size ? sbi->s_es.s_desc_size
						  : 32;

	sbi->s_blocks_count = sbi->s_es.s_blocks_count_lo |
			     ((u64)sbi->s_es.s_blocks_count_hi << 32);
	sbi->s_groups_count =
	    (sbi->s_blocks_count + sbi->s_blocks_per_group - 1) /
	    sbi->s_blocks_per_group;

	sb->s_blocksize = sbi->s_blocksize;
	sb->s_blocksize_bits = sbi->s_blocksize_bits;
	sb->s_fs_info = sbi;
	sbi->s_dev = sb->s_dev;

	infof("ext4: %u blocks, %u groups, blocksize=%u, inodes/group=%u",
	      (u32)sbi->s_blocks_count, sbi->s_groups_count,
	      sbi->s_blocksize, sbi->s_inodes_per_group);

	return 0;
}

int ext4_read_block(dev_t dev, u32 block_size, u64 block, void *buf)
{
	u32 sectors = block_size / BLOCK_SIZE;
	u64 sector = block * sectors;

	for (u32 i = 0; i < sectors; i++) {
		struct buf *b = bread(dev, sector + i);
		if (!b)
			return -EIO;
		memcpy((u8 *)buf + i * BLOCK_SIZE, b->data, BLOCK_SIZE);
		brelse(b);
	}
	return 0;
}

int ext4_write_block(dev_t dev, u32 block_size, u64 block, const void *buf)
{
	u32 sectors = block_size / BLOCK_SIZE;
	u64 sector = block * sectors;

	for (u32 i = 0; i < sectors; i++) {
		struct buf *b = bread(dev, sector + i);
		if (!b)
			return -EIO;
		memcpy(b->data, (const u8 *)buf + i * BLOCK_SIZE, BLOCK_SIZE);
		bwrite(b);
		brelse(b);
	}
	return 0;
}

int ext4_read_gdesc(struct ext4_sb_info *sbi, u32 group,
		    struct ext4_group_desc *desc)
{
	u64 gdt_block = (EXT4_SUPERBLOCK_OFFSET / sbi->s_blocksize) + 1;
	u32 gdt_off_per_block = sbi->s_blocksize / sbi->s_desc_size;
	u64 block = gdt_block + group / gdt_off_per_block;
	u32 off = (group % gdt_off_per_block) * sbi->s_desc_size;

	void *buf = kzalloc_page();
	if (!buf)
		return -ENOMEM;

	int ret = ext4_read_block(sbi->s_dev, sbi->s_blocksize, block, buf);
	if (ret == 0)
		memcpy(desc, (u8 *)buf + off, sizeof(*desc));

	kfree_page(buf);
	return ret;
}

struct ext4_sb_info *ext4_create_sbi(void)
{
	return kzalloc(sizeof(struct ext4_sb_info));
}

void ext4_free_sbi(struct ext4_sb_info *sbi)
{
	kfree(sbi);
}
