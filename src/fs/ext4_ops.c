/*
 * ext4_ops.c — VFS callbacks, filesystem type registration and mount.
 */
#include <fs/ext4.h>
#include <fs/super.h>
#include <fs/inode.h>
#include <fs/dentry.h>
#include <fs/file.h>
#include <fs/vfs.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/log.h>
#include <hal/uart.h>
#include <misc/errno.h>

/* forward declarations */
static struct file_operations ext4_dir_fops;

/* ── inode operations ── */

static struct inode *ext4_alloc_inode(struct super_block *sb)
{
	struct inode *inode = kzalloc(sizeof(*inode));
	return inode;
}

static void ext4_destroy_inode(struct inode *inode)
{
	if (inode->i_private)
		kfree(inode->i_private);
	kfree(inode);
}

static int ext4_write_inode(struct inode *inode)
{
	struct ext4_inode raw;
	ext4_vfs_to_inode(inode, &raw);
	return ext4_inode_write(inode->i_sb, inode->i_ino, &raw);
}

static void ext4_put_super(struct super_block *sb)
{
	if (sb->s_fs_info)
		ext4_free_sbi(sb->s_fs_info);
}

static struct super_operations ext4_sops = {
	.alloc_inode = ext4_alloc_inode,
	.destroy_inode = ext4_destroy_inode,
	.write_inode = ext4_write_inode,
	.put_super = ext4_put_super,
};

/* ── directory inode operations ── */

static struct dentry *ext4_lookup(struct inode *dir, struct dentry *dentry)
{
	u32 ino;
	int ret = ext4_dir_lookup(dir, &dentry->d_name, &ino);
	if (ret < 0)
		return NULL;

	// printf("ext4_lookup: name='%s' ino=%u\n", dentry->d_name.name, ino);

	struct inode *inode = inode_get(dir->i_sb, ino);
	if (!inode)
		return NULL;

	struct ext4_inode raw;
	if (ext4_inode_read(dir->i_sb, ino, &raw) == 0) {
		ext4_inode_to_vfs(dir->i_sb, &raw, inode);
		inode->i_ino = ino;
		// printf("ext4_lookup: name='%s' ino=%u mode=0%o (dir=%d reg=%d)\n", dentry->d_name.name, ino, inode->i_mode, S_ISDIR(inode->i_mode), S_ISREG(inode->i_mode));
		inode->i_state = 0;
	} else {
		inode_put(inode);
		return NULL;
	}

	dentry->d_inode = inode;
	if (S_ISDIR(inode->i_mode)) {
		inode->i_op = &ext4_dir_iops;
		inode->i_fop = &ext4_dir_fops;
	} else if (S_ISLNK(inode->i_mode)) {
		inode->i_op = &ext4_dir_iops; /* for readlink */
	} else {
		inode->i_fop = &ext4_file_fops;
	}

	return dentry;
}

static int ext4_create(struct inode *dir, struct dentry *dentry, u32 mode)
{
	struct ext4_inode raw;
	memset(&raw, 0, sizeof(raw));
	raw.i_mode = mode;
	raw.i_uid = 0;
	raw.i_gid = 0;
	raw.i_links_count = 1;
	raw.i_size_lo = 0;
	raw.i_size_hi = 0;

	static u32 next_ino = 200;
		u32 ino = next_ino++;
	raw.i_osd1 = ino;

	if (ext4_inode_write(dir->i_sb, ino, &raw) < 0)
		return -EIO;

	ext4_dir_create_entry(dir, ino, dentry->d_name.name,
			     dentry->d_name.len, mode);

	struct inode *inode = inode_get(dir->i_sb, ino);
	if (!inode)
		return -ENOMEM;
	ext4_inode_to_vfs(dir->i_sb, &raw, inode);
	inode->i_ino = ino;
	inode->i_fop = &ext4_file_fops;
	dentry->d_inode = inode;

	return 0;
}

static int ext4_mkdir(struct inode *dir, struct dentry *dentry, u32 mode)
{
	return ext4_create(dir, dentry, mode | EXT2_S_IFDIR);
}

static int ext4_unlink(struct inode *dir, struct dentry *dentry)
{
	return ext4_dir_delete_entry(dir, dentry->d_name.name,
				     dentry->d_name.len);
}

static int ext4_rmdir(struct inode *dir, struct dentry *dentry)
{
	return ext4_unlink(dir, dentry);
}

static int ext4_readlink(struct inode *inode, char *buf, int bufsize)
{
	struct ext4_inode_info *ei = inode->i_private;
	struct ext4_inode *raw = &ei->raw;

	/* fast symlink: target stored directly in i_block (≤60 bytes) */
	if (inode->i_blocks == 0) {
		int len = inode->i_size < bufsize ? inode->i_size : bufsize;
		memcpy(buf, raw->i_block, len);
		return len;
	}

	/* slow symlink: target stored in data blocks */
	int total = 0;
	loff_t pos = 0;
	if (inode->i_fop && inode->i_fop->read) {
		total = inode->i_fop->read(NULL, buf, bufsize, &pos);
	}
	return total;
}

struct inode_operations ext4_dir_iops = {
	.lookup = ext4_lookup,
	.create = ext4_create,
	.mkdir = ext4_mkdir,
	.unlink = ext4_unlink,
	.rmdir = ext4_rmdir,
	.readlink = ext4_readlink,
};

/* ── file operations ── */

static int ext4_file_open(struct inode *inode, struct file *file)
{
	return 0;
}

static int ext4_file_release(struct inode *inode, struct file *file)
{
	return 0;
}

struct file_operations ext4_file_fops = {
	.read = ext4_file_read,
	.write = ext4_file_write,
	.open = ext4_file_open,
	.release = ext4_file_release,
};

static struct file_operations ext4_dir_fops = {
	.readdir = ext4_readdir,
	.open = ext4_file_open,
	.release = ext4_file_release,
};

/* ── filesystem type ── */

static struct super_block *ext4_mount(struct file_system_type *type,
				      dev_t dev, void *data)
{
	struct super_block *sb = super_alloc(type, dev);
	if (!sb)
		return NULL;

	struct ext4_sb_info *sbi = ext4_create_sbi();
	if (!sbi) {
		super_free(sb);
		return NULL;
	}

	infof("ext4: reading superblock...");
	uart_out_flush();
	if (ext4_read_sb(sb, sbi) < 0) {
		errorf("ext4: superblock read failed");
		ext4_free_sbi(sbi);
		super_free(sb);
		return NULL;
	}
	infof("ext4: superblock OK");

	sb->s_op = &ext4_sops;

	struct dentry *root = dentry_root(sb);
	if (!root) {
		ext4_free_sbi(sbi);
		super_free(sb);
		return NULL;
	}

	infof("ext4: reading root inode...");
	uart_out_flush();
	struct ext4_inode raw;
	if (ext4_inode_read(sb, EXT4_ROOT_INO, &raw) < 0) {
		errorf("ext4: root inode read failed");
		ext4_free_sbi(sbi);
		super_free(sb);
		return NULL;
	}

	struct inode *root_inode = inode_alloc(sb);
	if (!root_inode) {
		ext4_free_sbi(sbi);
		super_free(sb);
		return NULL;
	}

	ext4_inode_to_vfs(sb, &raw, root_inode);
	root_inode->i_ino = EXT4_ROOT_INO;
	root_inode->i_op = &ext4_dir_iops;
	root_inode->i_fop = &ext4_dir_fops;
	root_inode->i_state = 0;

	root->d_inode = root_inode;
	sb->s_root = root;

	super_register(sb);

	infof("ext4: mounted successfully");
	return sb;
}

static struct file_system_type ext4_fs_type = {
	.name = "ext4",
	.mount = ext4_mount,
	.kill_sb = NULL,
};

void ext4_init(void)
{
	register_filesystem(&ext4_fs_type);
	infof("ext4 filesystem registered");
}
