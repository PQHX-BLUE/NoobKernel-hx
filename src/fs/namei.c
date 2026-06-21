#include <fs/namei.h>
#include <fs/vfs.h>
#include <fs/dentry.h>
#include <fs/inode.h>
#include <fs/super.h>
#include <misc/log.h>
#include <misc/errno.h>
#include <misc/complier.h>
#include <misc/string.h>
#include <mm/kalloc.h>
#include <task/proc.h>

static int vfs_get_name(const char *path, char *name, u32 *len)
{
	if (!path || !name || !len) {
		return -EINVAL;
	}

	u32 i = 0;
	while (path[i] && path[i] != '/' && i < NAME_MAX) {
		name[i] = path[i];
		i++;
	}

	name[i] = '\0';
	*len = i;

	return 0;
}

static const char *vfs_skip_slashes(const char *path)
{
	if (!path) {
		return NULL;
	}

	while (*path == '/') {
		path++;
	}

	return path;
}

static struct dentry *vfs_lookup_single(struct dentry *base, const char *name,
					u32 len)
{
	if (!base || !name || len == 0) {
		return PTR(EINVAL);
	}

	if (!base->d_inode || !S_ISDIR(base->d_inode->i_mode)) {
		return PTR(ENOTDIR);
	}

	if (!base->d_inode->i_op || !base->d_inode->i_op->lookup) {
		return PTR(ENOSYS);
	}

	struct qstr qstr;
	qstr.name = (char *)name;
	qstr.len = len;
	qstr.hash = hash_string(name, len);

	struct dentry *dentry = dentry_lookup(base->d_sb, base, &qstr);
	if (dentry) {
		return dentry;
	}

	dentry = dentry_alloc(base, base->d_sb, name);
	if (IS_ERR(dentry)) {
		return dentry;
	}

	struct dentry *result =
	    base->d_inode->i_op->lookup(base->d_inode, dentry);
	if (IS_ERR(result)) {
		dentry_free(dentry);
		return result;
	}

	if (!result) {
		dentry_free(dentry);
		return PTR(ENOENT);
	}

	if (result != dentry) {
		dentry_free(dentry);
		dentry = result;
	}

	dentry_insert(dentry);
	return dentry;
}

int vfs_path_walk(struct nameidata *nd, const char *path)
{
	if (!nd || !path) {
		return -EINVAL;
	}

	struct dentry *dentry = nd->dentry;
	if (!dentry) {
		return -ENOENT;
	}

	path = vfs_skip_slashes(path);
	if (!*path) {
		nd->dentry = dentry;
		nd->inode = dentry->d_inode;
		return 0;
	}

	char name[NAME_MAX + 1];
	u32 len;
	int first = 1;

	while (*path) {
		int ret = vfs_get_name(path, name, &len);
		if (ret < 0) {
			if (!first)
				dentry_put(dentry);
			return ret;
		}

		if (strcmp(name, ".") == 0) {
			nd->last_type = LAST_DOT;
		} else if (strcmp(name, "..") == 0) {
			nd->last_type = LAST_DOTDOT;
			if (dentry->d_parent && dentry->d_parent != dentry) {
				struct dentry *parent = dentry->d_parent;
				dentry_get(parent);
				if (!first)
					dentry_put(dentry);
				dentry = parent;
			}
		} else {
			nd->last_type = LAST_NORM;

			struct dentry *next =
			    vfs_lookup_single(dentry, name, len);
			if (IS_ERR(next)) {
				if (!first)
					dentry_put(dentry);
				return PTR_ERR(next);
			}

			if (!first)
				dentry_put(dentry);
			dentry = next;
		}
		first = 0;

		path += len;
		path = vfs_skip_slashes(path);

		if (!*path) {
			break;
		}

		if (!dentry->d_inode || !S_ISDIR(dentry->d_inode->i_mode)) {
			dentry_put(dentry);
			return -ENOTDIR;
		}
	}

	nd->dentry = dentry;
	nd->inode = dentry->d_inode;

	qstr_init(&nd->last, name);

	return 0;
}

struct dentry *vfs_path_lookup(struct dentry *base, const char *path, u32 flags)
{
	if (!path) {
		return PTR(EINVAL);
	}

	/* absolute paths always start from the root */
	if (path[0] == '/') {
		base = vfs_get_root();
		if (!base) {
			return PTR(ENOENT);
		}
	} else if (!base) {
		base = thiscpu()->proc->pwd;
		if (!base) {
			base = vfs_get_root();
		}
		if (!base) {
			return PTR(ENOENT);
		}
	}

	dentry_get(base);

	struct nameidata nd;
	nd.dentry = base;
	nd.inode = base->d_inode;
	nd.flags = flags;
	nd.last_type = LAST_NORM;
	nd.depth = 0;

	int ret = vfs_path_walk(&nd, path);
	if (ret < 0) {
		dentry_put(base);
		return PTR(-(long)ret);
	}

	/* follow symlinks (max 8 hops) */
	int follow = 0;
	while (nd.inode && S_ISLNK(nd.inode->i_mode) && follow < 8) {
		if (!nd.inode->i_op || !nd.inode->i_op->readlink)
			break;

		char target[PATH_MAX];
		int len = nd.inode->i_op->readlink(nd.inode, target,
						   PATH_MAX - 1);
		if (len <= 0)
			break;
		target[len] = '\0';

		struct dentry *sym_dentry = nd.dentry;
		struct dentry *new_base;

		if (target[0] == '/') {
			/* absolute symlink: restart from root */
			new_base = vfs_get_root();
		} else {
			/* relative symlink: resolve from symlink's parent */
			new_base = sym_dentry->d_parent;
		}
		if (!new_base) {
			ret = -ENOENT;
			break;
		}

		dentry_get(new_base);
		struct nameidata nd2;
		nd2.dentry = new_base;
		nd2.inode = new_base->d_inode;
		nd2.flags = flags;
		nd2.last_type = LAST_NORM;
		nd2.depth = 0;

		ret = vfs_path_walk(&nd2, target);
		dentry_put(new_base);
		if (ret < 0)
			break;

		dentry_put(nd.dentry);
		nd.dentry = nd2.dentry;
		nd.inode = nd2.inode;
		follow++;
	}

	dentry_put(base);
	if (ret < 0) {
		dentry_put(nd.dentry);
		return PTR(-(long)ret);
	}
	return nd.dentry;
}

struct dentry *vfs_lookup_one_len(struct dentry *base, const char *name,
				  u32 len)
{
	if (!base || !name || len == 0) {
		return PTR(EINVAL);
	}

	return vfs_lookup_single(base, name, len);
}

int vfs_path_parent(struct dentry *base, const char *path, struct path *parent,
		    struct qstr *last)
{
	if (!path || !parent || !last) {
		return -EINVAL;
	}

	if (!base) {
		base = thiscpu()->proc->pwd;
		if (!base) {
			base = vfs_get_root();
		}
		if (!base) {
			return -ENOENT;
		}
	}

	dentry_get(base);

	char name[NAME_MAX + 1];
	u32 len;

	const char *p = path;
	const char *last_start = NULL;
	struct dentry *current = base;

	p = vfs_skip_slashes(p);

	while (*p) {
		last_start = p;

		int ret = vfs_get_name(p, name, &len);
		if (ret < 0) {
			dentry_put(base);
			return ret;
		}

		p += len;
		p = vfs_skip_slashes(p);

		if (*p) {
			struct dentry *next =
			    vfs_lookup_single(current, name, len);
			if (IS_ERR(next)) {
				dentry_put(base);
				return PTR_ERR(next);
			}

			if (current != base) {
				dentry_put(current);
			}
			current = next;
		}
	}

	parent->dentry = current;
	parent->inode = current->d_inode;

	if (last_start) {
		vfs_get_name(last_start, name, &len);
		qstr_init(last, name);
	} else {
		qstr_init(last, "");
	}

	return 0;
}
