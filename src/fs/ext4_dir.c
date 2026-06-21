/*
 * ext4_dir.c — directory entry parsing and lookup.
 */
#include <fs/ext4.h>
#include <fs/inode.h>
#include <fs/dentry.h>
#include <fs/super.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/errno.h>
#include <fs/file.h>

#define EXT4_FT_UNKNOWN  0
#define EXT4_FT_REG_FILE 1
#define EXT4_FT_DIR      2

int ext4_dir_lookup(struct inode *dir, const struct qstr *name, u32 *out_ino)
{
	struct ext4_sb_info *sbi = dir->i_sb->s_fs_info;
	static u8 dir_buf[4096];
	u8 *block_buf = dir_buf;

	static u8 file_buf[4096];
	u64 pos = 0;
	int found = 0;

	while (pos < dir->i_size) {
		u64 pblock;
		u64 len = sbi->s_blocksize;
		int ret = ext4_file_get_block(dir, pos, &pblock, NULL);
		if (ret < 0)
			break;
		if (len > dir->i_size - pos)
			len = dir->i_size - pos;

		ret = ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
				     block_buf);
		if (ret < 0)
			break;

		memcpy(file_buf, block_buf, len < sizeof(file_buf) ? len : sizeof(file_buf));
		u32 off = 0;
		while (off < len && off < (u32)(dir->i_size - pos)) {
			struct ext4_dir_entry_2 *de =
			    (struct ext4_dir_entry_2 *)(file_buf + off);
			if (de->rec_len == 0)
				break;
			if (de->inode == 0) {
				off += de->rec_len;
				continue;
			}

			// if (de->name_len > 0 && de->name_len < 256) {
			// 	printf("ext4_dir: scan '%.*s' ino=%u rlen=%u\n",
			// 	       de->name_len, de->name, de->inode, de->rec_len);
			// }

			if (de->name_len == name->len &&
			    memcmp(de->name, name->name, name->len) == 0) {
				*out_ino = de->inode;
				found = 1;
				break;
			}
			off += de->rec_len;
		}
		if (found)
			break;
		pos += len;
	}

	return found ? 0 : -ENOENT;
}

static int ext4_dir_add_entry(struct inode *dir, u32 ino, const char *name,
			      int name_len, u8 file_type)
{
	struct ext4_sb_info *sbi = dir->i_sb->s_fs_info;
	void *block_buf = kzalloc_page();
	if (!block_buf)
		return -ENOMEM;

	u64 pos = 0;
	int done = 0;

	while (pos < dir->i_size && !done) {
		u64 pblock;
		ext4_file_get_block(dir, pos, &pblock, NULL);
		ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
			       block_buf);

		u32 off = 0;
		while (off < sbi->s_blocksize) {
			struct ext4_dir_entry_2 *de =
			    (struct ext4_dir_entry_2 *)((u8 *)block_buf + off);
			if (de->rec_len == 0)
				break;
			if (de->inode == 0) {
				off += de->rec_len;
				continue;
			}

			u16 min_len = 8 + de->name_len;
			min_len = (min_len + 3) & ~3;
			if (de->rec_len >= min_len + 8 + name_len) {
				u16 new_rec_len = (8 + name_len + 3) & ~3;
				struct ext4_dir_entry_2 *new_de =
				    (struct ext4_dir_entry_2 *)((u8 *)de +
								min_len);
				new_de->inode = ino;
				new_de->rec_len = de->rec_len - min_len;
				new_de->name_len = name_len;
				new_de->file_type = file_type;
				memcpy(new_de->name, name, name_len);
				de->rec_len = min_len;
				ext4_write_block(sbi->s_dev, sbi->s_blocksize,
						pblock, block_buf);
				done = 1;
				break;
			}
			off += de->rec_len;
		}
		pos += sbi->s_blocksize;
	}

	if (!done) {
		u64 new_block;
		ext4_file_alloc_block(dir, pos, &new_block);
		u32 blk_bytes = sbi->s_blocksize;
		void *new_buf = kzalloc(blk_bytes);
		if (new_buf) {
			struct ext4_dir_entry_2 *de =
			    (struct ext4_dir_entry_2 *)new_buf;
			de->inode = ino;
			de->rec_len = sbi->s_blocksize;
			de->name_len = name_len;
			de->file_type = file_type;
			memcpy(de->name, name, name_len);
			ext4_write_block(sbi->s_dev, sbi->s_blocksize,
					new_block, new_buf);
			dir->i_size += sbi->s_blocksize;
			kfree(new_buf);
			done = 1;
		}
	}

	kfree_page(block_buf);
	return done ? 0 : -ENOSPC;
}

int ext4_dir_create_entry(struct inode *dir, u32 ino,
			  const char *name, int name_len, u32 mode)
{
	u8 type = (mode & EXT2_S_IFMT) == EXT2_S_IFDIR ? EXT4_FT_DIR
						       : EXT4_FT_REG_FILE;
	return ext4_dir_add_entry(dir, ino, name, name_len, type);
}

int ext4_dir_delete_entry(struct inode *dir, const char *name, int name_len)
{
	struct ext4_sb_info *sbi = dir->i_sb->s_fs_info;
	void *block_buf = kzalloc_page();
	if (!block_buf)
		return -ENOMEM;

	u64 pos = 0;
	int found = 0;

	while (pos < dir->i_size && !found) {
		u64 pblock;
		ext4_file_get_block(dir, pos, &pblock, NULL);
		ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
			       block_buf);

		u32 off = 0;
		while (off < sbi->s_blocksize) {
			struct ext4_dir_entry_2 *de =
			    (struct ext4_dir_entry_2 *)((u8 *)block_buf + off);
			if (de->rec_len == 0)
				break;
			if (de->inode == 0) {
				off += de->rec_len;
				continue;
			}

			if (de->name_len == (u8)name_len &&
			    memcmp(de->name, name, name_len) == 0) {
				de->inode = 0;
				ext4_write_block(sbi->s_dev, sbi->s_blocksize,
						pblock, block_buf);
				found = 1;
				break;
			}
			off += de->rec_len;
		}
		pos += sbi->s_blocksize;
	}

	kfree_page(block_buf);
	return found ? 0 : -ENOENT;
}

int ext4_readdir(struct file *file, void *buf, size_t count, loff_t *pos)
{
	struct inode *dir = file->f_inode;
	struct ext4_sb_info *sbi = dir->i_sb->s_fs_info;
	void *block_buf = kzalloc_page();
	if (!block_buf)
		return -ENOMEM;

	size_t total = 0;
	u64 off = *pos;

	while (total + 64 <= count && off < dir->i_size) {
		u64 pblock;
		if (ext4_file_get_block(dir, off, &pblock, NULL) < 0)
			break;

		ext4_read_block(sbi->s_dev, sbi->s_blocksize, pblock,
			       block_buf);

		u32 blk_off = off % sbi->s_blocksize;
		while (blk_off < sbi->s_blocksize && total + 64 <= count) {
			struct ext4_dir_entry_2 *de =
			    (struct ext4_dir_entry_2 *)((u8 *)block_buf +
						       blk_off);
			if (de->rec_len == 0)
				break;
			if (de->inode == 0) {
				blk_off += de->rec_len;
				continue;
			}

			u16 reclen = offsetof(struct linux_dirent64, d_name) +
				     de->name_len + 1;
			reclen = ALIGN_UP(reclen, 8);
			if (total + reclen > count)
				break;

			struct linux_dirent64 *lde =
			    (struct linux_dirent64 *)((u8 *)buf + total);
			lde->d_ino = de->inode;
			lde->d_off = off + blk_off + de->rec_len;
			lde->d_reclen = reclen;
			lde->d_type = de->file_type;
			memcpy(lde->d_name, de->name, de->name_len);
			lde->d_name[de->name_len] = '\0';

			total += reclen;
			blk_off += de->rec_len;
		}
		off = (off & ~((u64)sbi->s_blocksize - 1)) + sbi->s_blocksize;
	}

	*pos = off;
	kfree_page(block_buf);
	return total;
}
