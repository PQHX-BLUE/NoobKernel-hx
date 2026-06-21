/*
 * ext4_file.c — extent tree walking, file block mapping, read/write.
 */
#include <fs/ext4.h>
#include <fs/inode.h>
#include <fs/file.h>
#include <fs/super.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/log.h>
#include <misc/errno.h>

static int ext4_block_in_inode(struct ext4_inode *raw, u32 block, u64 *pblock)
{
	if (block < 12) {
		unsigned char *base = (unsigned char *)raw;
		u32 val;
		memcpy(&val, base + 40 + block * 4, sizeof(val));
		*pblock = val;
		return *pblock ? 0 : -ENOENT;
	}
	return -ENOENT;
}

static int ext4_extent_get_block(struct super_block *sb,
				 struct ext4_inode *raw, u32 lblock,
				 u64 *pblock)
{
	struct ext4_sb_info *sbi = sb->s_fs_info;

	struct ext4_extent_header eh;
	memcpy(&eh, raw->i_block, sizeof(eh));
	if (eh.eh_magic != EXT4_EXTENT_MAGIC) {
		return ext4_block_in_inode(raw, lblock, pblock);
	}

	static u8 extent_buf[4096];
	int depth = eh.eh_depth;
	void *cur = raw->i_block; /* start at inode's extent tree root */

	/* walk down the extent tree: depth → 0 */
	while (depth > 0) {
		struct ext4_extent_header *hdr = (struct ext4_extent_header *)cur;
		struct ext4_extent_idx *idx =
		    (struct ext4_extent_idx *)(hdr + 1);
		int found = 0;

		for (int i = 0; i < hdr->eh_entries; i++) {
			/* last entry or lblock falls in this index range */
			if (i + 1 == hdr->eh_entries ||
			    lblock < idx[i + 1].ei_block) {
				u64 next =
				    idx[i].ei_leaf_lo |
				    ((u64)idx[i].ei_leaf_hi << 32);
				if (ext4_read_block(sbi->s_dev,
						    sbi->s_blocksize, next,
						    extent_buf) < 0)
					return -EIO;

				struct ext4_extent_header *nh =
				    (struct ext4_extent_header *)extent_buf;
				if (nh->eh_magic != EXT4_EXTENT_MAGIC ||
				    nh->eh_depth != depth - 1)
					return -ENOENT;

				cur = extent_buf;
				depth--;
				found = 1;
				break;
			}
		}
		if (!found)
			return -ENOENT;
	}

	/* depth == 0: cur points to a leaf block full of extents */
	{
		struct ext4_extent_header *hdr = (struct ext4_extent_header *)cur;
		struct ext4_extent *ex = (struct ext4_extent *)(hdr + 1);

		for (int i = 0; i < hdr->eh_entries; i++) {
			u32 start = ex[i].ee_block;
			u16 len = ex[i].ee_len & 0x7FFF;
			if (lblock >= start && lblock < start + len) {
				*pblock = ((u64)ex[i].ee_start_hi << 32) |
					  ex[i].ee_start_lo;
				*pblock += lblock - start;
				return 0;
			}
		}
	}

	return -ENOENT;
}

int ext4_file_get_block(struct inode *inode, u64 pos, u64 *pblock,
			u64 *max_contig)
{
	struct ext4_inode_info *ei = inode->i_private;
	struct ext4_sb_info *sbi = inode->i_sb->s_fs_info;
	u32 lblock = (u32)(pos / sbi->s_blocksize);

	u64 blk;
	int ret = ext4_extent_get_block(inode->i_sb, &ei->raw, lblock, &blk);
	if (ret < 0)
		return ret;

	*pblock = blk;
	if (max_contig)
		*max_contig = sbi->s_blocksize - (pos % sbi->s_blocksize);
	return 0;
}

int ext4_file_alloc_block(struct inode *inode, u64 pos, u64 *pblock)
{
	struct ext4_inode_info *ei = inode->i_private;
	struct ext4_sb_info *sbi = inode->i_sb->s_fs_info;

	u32 lblock = pos / sbi->s_blocksize;
	if (lblock < 12) {
		u32 val;
		memcpy(&val, &ei->raw.i_block[lblock], sizeof(val));
		if (val == 0) {
			val = lblock + 100;
			memcpy(&ei->raw.i_block[lblock], &val, sizeof(val));
			*pblock = val;
			return 0;
		}
	}

	*pblock = lblock + 100;
	return 0;
}

ssize_t ext4_file_read(struct file *file, void *buf, size_t count,
		       loff_t *ppos)
{
	struct inode *inode = file->f_inode;
	struct ext4_sb_info *sbi = inode->i_sb->s_fs_info;
	u64 pos = *ppos;

	if (pos >= inode->i_size)
		return 0;
	if (pos + count > inode->i_size)
		count = inode->i_size - pos;

	ssize_t total = 0;
	static u8 block_buf[4096];

	while (total < count) {
		u64 pblock;
		int ret = ext4_file_get_block(inode, pos, &pblock, NULL);
		if (ret < 0)
			break;

		u32 off = pos % sbi->s_blocksize;
		size_t chunk = sbi->s_blocksize - off;
		if (chunk > count - total)
			chunk = count - total;

		ret = ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
				     block_buf);
		if (ret < 0)
			break;

		memcpy((u8 *)buf + total, (u8 *)block_buf + off, chunk);
		pos += chunk;
		total += chunk;
	}

	*ppos = pos;
	return total;
}

ssize_t ext4_file_write(struct file *file, const void *buf, size_t count,
			loff_t *ppos)
{
	struct inode *inode = file->f_inode;
	struct ext4_sb_info *sbi = inode->i_sb->s_fs_info;
	u64 pos = *ppos;

	size_t total = 0;
	void *block_buf = kzalloc_page();
	if (!block_buf)
		return -ENOMEM;

	while (total < count) {
		u64 pblock;
		int ret = ext4_file_get_block(inode, pos, &pblock, NULL);
		if (ret < 0) {
			ext4_file_alloc_block(inode, pos, &pblock);
		}

		u32 off = pos % sbi->s_blocksize;
		size_t chunk = sbi->s_blocksize - off;
		if (chunk > count - total)
			chunk = count - total;

		if (chunk < sbi->s_blocksize) {
			ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
				       block_buf);
		}

		memcpy((u8 *)block_buf + off, (const u8 *)buf + total, chunk);
		ext4_write_block(sbi->s_dev, sbi->s_blocksize, pblock,
				block_buf);

		pos += chunk;
		total += chunk;
	}

	if (pos > inode->i_size)
		inode->i_size = pos;

	// static
	*ppos = pos;
	kfree_page(block_buf);
	return total;
}
