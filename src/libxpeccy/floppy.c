#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "floppy.h"

static unsigned flp_gen = 0;		// the last Floppy.gen given, of every machine's drives
static int interleave = 8;		// 1,9,2,10...: the order TR-DOS formats in

Floppy* flpCreate(int id, cbflpirq cb, void* p) {
	Floppy* flp = (Floppy*)malloc(sizeof(Floppy));
	memset(flp,0x00,sizeof(Floppy));
	flp->data = (flpTrack*)calloc(256, sizeof(flpTrack));
	flp->id = id;
	flp->fitted = 1;
	flp->trk80 = 1;
	flp->doubleSide = 1;
	flp->trk = 0;
	flp->pos = 0;
	flp->path = NULL;
	flp->insert = 0;
	flp->door = 0;
	flp->dwait = 0;
	flp->xirq = cb;
	flp->xptr = p;
	flp_set_hd(flp, 0);
	return flp;
}

void flpDestroy(Floppy* flp) {
	for (int i = 0; i < 256; i++)
		flp_track_written(flp, i);
	free(flp->path);
	free(flp->data);
	free(flp->bootTrk);
	free(flp);
}

void flp_track_written(Floppy* flp, int tr) {
	flpTrack* t = &flp->data[tr & 0xff];
	for (int i = 0; i < t->nweak; i++)
		free(t->weak[i].data);
	free(t->weak);
	t->weak = NULL;
	t->nweak = 0;
	free(t->raw);
	t->raw = NULL;
	t->rawlen = 0;
	t->rawfmt = 0;
	flp->bootLeft = 0;		// made for the disk as it was
}

void flp_keep_raw(Floppy* flp, int tr, const unsigned char* data, int len, int fmt) {
	flpTrack* t = &flp->data[tr & 0xff];
	free(t->raw);
	t->raw = (len > 0) ? (unsigned char*)malloc(len) : NULL;
	t->rawlen = t->raw ? len : 0;
	t->rawfmt = t->raw ? fmt : 0;
	if (t->raw) memcpy(t->raw, data, len);
}

void flp_add_weak(Floppy* flp, int tr, int pos, int len, int copies, const unsigned char* data, int made) {
	flpTrack* t = &flp->data[tr & 0xff];
	if ((len < 1) || (copies < 2)) return;
	flpWeak* lst = (flpWeak*)realloc(t->weak, (t->nweak + 1) * sizeof(flpWeak));
	if (!lst) return;
	t->weak = lst;
	unsigned char* buf = (unsigned char*)malloc((size_t)len * copies);
	if (!buf) return;
	memcpy(buf, data, (size_t)len * copies);
	lst[t->nweak].pos = pos;
	lst[t->nweak].len = len;
	lst[t->nweak].copies = copies;
	lst[t->nweak].made = made;
	lst[t->nweak].data = buf;
	t->nweak++;
}

// the read of a weak sector this revolution gives, or the track's own byte
static unsigned char flp_byte(Floppy* flp, flpTrack* t) {
	for (int i = 0; i < t->nweak; i++) {
		flpWeak* w = &t->weak[i];
		int off = flp->pos - w->pos;
		if ((off >= 0) && (off < w->len))
			return w->data[(flp->revs % w->copies) * w->len + off];
	}
	return t->byte[flp->pos];
}

int flp_boot_shown(const Floppy* flp) {
	return flp->bootLeft && (flp->bootGen == flp->gen);
}

// The track under the head: the boot file's where one is shown, for the disk it was made for
static inline flpTrack* flp_under(Floppy* flp, int hd) {
	if (flp_boot_shown(flp) && (flp->trk == flp->bootCyl) && (!hd || flp->bootCyl))
		return &flp->bootTrk[hd];
	return &flp->data[(flp->trk << 1) | hd];
}

void flp_set_path(Floppy* flp, const char* path) {
	flp->gen = ++flp_gen;
	flp->file.ok = 0;
	if (path) {
		flp->path = realloc(flp->path, strlen(path) + 1);
		strcpy(flp->path, path);
	} else {
		free(flp->path);
		flp->path = NULL;
	}
}

void flp_set_hd(Floppy* flp, int hd) {
	if (flp) flp->trklen = hd ? TRKLEN_HD : TRKLEN_DD;
}

void flp_set_interleave(int iv) {
	if ((iv > 0) && (iv < 9)) {
		interleave = iv;
	}
}

int flp_get_interleave() {
	return interleave;
}

void flp_touch(Floppy* flp) {
	flp->changed = 1;
	flp->writes++;
}

static void flp_wrote(Floppy* flp, int cyl) {
	flp_touch(flp);
	x_media_writes++;
	if (cyl >= flp->wcyls) flp->wcyls = cyl + 1;
}

int flp_wr_track(Floppy* flp, int tr) {
	x_media_wanted += x_media_spec;
	flp->bootLeft = 0;		// a write is the disk's own
	if (x_runahead || x_media_spec) return 0;	// this frame is going to be rolled back
	if (!flp->insert || ((tr & 1) && !flp->doubleSide)) return 0;
	flp_wrote(flp, tr >> 1);
	return 1;
}

void flpWr(Floppy* flp, int hd, unsigned char val) {
	flp->wr = 1;
	x_media_wanted += x_media_spec;
	flp->bootLeft = 0;		// a write is the disk's own
	if (x_runahead || x_media_spec) return;	// this frame is going to be rolled back
	hd &= 1;
	if (hd & !flp->doubleSide) return;	// saving on HD1 for SS Floppy
	if (flp->insert && flp->door) {
		flp_wrote(flp, flp->trk);
		flpTrack* t = &flp->data[(flp->trk << 1) | hd];
		if (t->nweak || t->raw) flp_track_written(flp, (flp->trk << 1) | hd);
		t->byte[flp->pos] = val;
	}
}

unsigned char flpRd(Floppy* flp, int hd) {
	flp->rd = 1;
	hd &= 1;
	if (!(flp->insert && flp->door)) return 0x00;
	if (hd && !flp->doubleSide) return 0x00;
	flpTrack* t = flp_under(flp, hd);
	return t->nweak ? flp_byte(flp, t) : t->byte[flp->pos];
}

// TODO: move disk spinning here (if motor is on)
void flp_sync(Floppy* flp, int ns) {
	if (flp->dwait > 0) {
		flp->dwait -= ns;
		if (flp->dwait <= 0) {		// to exactly 0 too: it would wait for good
			flp->dwait = 0;
			if (flp->door != flp->insert) {
				flp->xirq(IRQ_FDD_RDY, flp->xptr);
				flp->door = flp->insert;
			}
		}
	}
}

// cylinders of an image past any drive's 86 (esxDOS-style mounts, up to 128), else 0
int flp_wide(Floppy* flp) {
	if (flp->cyls <= 87) return 0;
	return (flp->cyls > 128) ? 128 : flp->cyls;
}

// The image's cylinders whatever the drive is set to, those written past them, and never
// fewer than the drive's
int flp_save_cyls(Floppy* flp) {
	int res = flp->trk80 ? 80 : 40;
	if (flp->cyls > res) res = flp->cyls;
	if (flp->wcyls > res) res = flp->wcyls;
	return (res > 128) ? 128 : res;
}

int flp_track_blank(Floppy* flp, int tr) {
	for (int i = 0; i < flp->trklen; i++) {
		if (flp->data[tr].byte[i]) return 0;
	}
	return 1;
}

// side 1 of a disk in a drive set single-sided is still the disk's
int flp_save_sides(Floppy* flp) {
	if (flp->doubleSide) return 2;
	for (int tr = 1; tr < 256; tr += 2) {
		if (!flp_track_blank(flp, tr)) return 2;
	}
	return 1;
}

// A drive stops at 86 (43 on a 40-track one); a wide image takes it to its last
int flp_last_cyl(Floppy* flp) {
	int wide = flp_wide(flp);
	return wide ? (wide - 1) : (flp->trk80 ? 86 : 43);
}

// What a netplay guest needs of the disk: flp_save_cyls(), and as far as the head goes the empty
// tracks a reader laid out past them (a TRD's 84). A file has no use for those, but without them
// the disk reads and writes otherwise
int flp_live_cyls(Floppy* flp) {
	int res = flp_save_cyls(flp);
	for (int c = flp_last_cyl(flp); c >= res; c--) {
		if (!flp_track_blank(flp, c << 1) || !flp_track_blank(flp, (c << 1) | 1)) return c + 1;
	}
	return res;
}

void flpStep(Floppy* flp, int dir) {
	int was = flp->trk;
	switch (dir) {
		case FLP_FORWARD:
			if (flp->trk < flp_last_cyl(flp)) flp->trk++;
			break;
		case FLP_BACK:
			if (flp->trk > 0) flp->trk--;
			break;
	}
	if ((was == flp->bootCyl) && (flp->trk != was)) flp->bootLeft = 0;
}

int flpNext(Floppy* flp, int fdcSide) {
	int res = 0;
	int hd = flp->doubleSide && fdcSide;
	if (flp->insert && flp->door) {
		flp->pos++;
		if (flp->pos >= flp->trklen) {
			flp->pos = 0;
			flp->revs++;
			res = 1;
		}
		flp->index = (flp->pos < 4) ? 1 : 0;		// ~90ms index pulse
		flp->field = flp_under(flp, hd)->field[flp->pos] & 0x0f;
	} else {
		flp->field = 0;
	}
	return res;
}

unsigned short getCrc(unsigned char* ptr, int len) {
	int crc = 0xffff;
	unsigned char val;
	int i;
	while (len--) {
		val = *ptr;
		crc ^= val << 8;
		for (i = 0; i < 8 ; i++) {
			if ((crc *= 2) & 0x10000) crc ^= 0x1021;
			crc &= 0xffff;		// only these 16 bits go on: no overflow over a long run
		}
		ptr++;
	}
	return  (crc & 0xffff);
}

static unsigned char trk_mark[4] = {0xc1,0xc1,0xc1,0xfc};
static unsigned char hd_mark[4] = {0xa1,0xa1,0xa1,0xfe};
static unsigned char dat_mark[4] = {0xa1,0xa1,0xa1,0xfb};

unsigned char* flp_format_sec(int tr, int hd, int sc, int n, int slen, int spc, char* data, unsigned char* ptr) {
	unsigned short crc;
	memset(ptr, 0x4e, 10); ptr += 10;
	memset(ptr, 0x00, 12); ptr += 12;
	unsigned char* stp = ptr;
	memcpy(ptr, hd_mark, 4); ptr += 4;
	*(ptr++) = tr & 0xff;
	*(ptr++) = hd & 1;
	*(ptr++) = sc & 0xff;
	*(ptr++) = n & 0xff;
	crc = getCrc(stp, ptr - stp);
	*(ptr++) = (crc >> 8) & 0xff;
	*(ptr++) = crc & 0xff;
	memset(ptr, 0x4e, 28); ptr += 28;	// 22
	memset(ptr, 0x00, 12); ptr += 12;
	stp = ptr;
	memcpy(ptr, dat_mark, 4); ptr += 4;
	if (data) {
		memcpy(ptr, data, slen);
		ptr += slen;
//		data += slen;
	} else {
		memset(ptr, 0x00, slen);
		ptr += slen;
	}
	crc = getCrc(stp, ptr - stp);
	*(ptr++) = (crc >> 8) & 0xff;
	*(ptr++) = crc & 0xff;
	ptr += spc;
	return ptr;
}

static int format_trk(int trk, int spt, int slen, int trklen, char* data, unsigned char* buf, int interleave) {
	int res = 1;
	int t = 128;
	int n = 0;		// 0:128, 1:256, 2:512, 3:1024, 4:2048
	int spc;
	int tr;
	int sc;
	int hd;
	unsigned char* ptr;
	char* dptr;
	while (t < slen) {
		t <<= 1;
		n++;
	}
	if ((n > 4) || (trk > 255) || (spt < 1)) {
		res = 0;
	} else {
		ptr = buf;
		slen = t;
		spc = (trklen - 60) / spt;	// minus: last gap(var) + 1st gap(12) + 1st sync(12) + track mark(4)
		spc -= (74 + slen);		// calc gap 3 size - minus: gap(10) + sync(12) + header mark(4) + crc(2) + gap(22 std, 28 for bk) + sync(12) + data mark(4) + sector size(slen) + crc(2)
		spc &= ~1;			// make it even (for BK disk system)
		if (spc < 10) {
			res = 0;
		} else {
			hd = trk & 1;
			tr = trk >> 1;
			memset(ptr, 0x4e, trklen);
			ptr += 12;				// 1st gap
			memset(ptr, 0x00, 12); ptr += 12;	// 1st sync
			memcpy(ptr, trk_mark, 4); ptr += 4;	// track gap
			for(t = 0; t < interleave; t++) {
				dptr = data + slen * t;		// start of 1st sector in group
				for (sc = t + 1; sc <= spt; sc += interleave) {		// sector numeration starts from 1
					ptr = flp_format_sec(tr, hd, sc, n, slen, spc, dptr, ptr);
					dptr += slen * interleave;
				}
			}
		}
	}
	return res;
}

int flp_format_trk_buf(int trk, int spt, int slen, int trklen, char* data, unsigned char* buf) {
	return format_trk(trk, spt, slen, trklen, data, buf, interleave);
}

int flp_format_trk(Floppy* flp, int trk, int spt, int slen, char* data) {
	int res = 1;
	if (trk > 255) {
		res = 0;
	} else {
		res = flp_format_trk_buf(trk, spt, slen, flp->trklen, data, flp->data[trk].byte);
		if (res) flpFillFields(flp, trk, 0);
	}
	return res;
}

void flpPrev(Floppy* flp, int fdcSide) {
	int hd = flp->doubleSide && fdcSide;
	if (flp->insert && flp->door) {
		if (flp->pos > 0) {
			flp->pos--;
		} else {
			flp->pos = flp->trklen - 1;
		}
		flp->field = flp_under(flp, hd)->field[flp->pos] & 0x0f;
	} else {
		flp->field = 0;
	}
}

void flpClearTrack(Floppy* flp,int tr) {
	flp_track_written(flp, tr);
	memset(flp->data[tr].byte, 0, TRKLEN_HD);
	memset(flp->data[tr].field, 0, TRKLEN_HD);
	memset(flp->data[tr].map, 0, sizeof(flp->data[tr].map));	// no sector found there either
}

void flpClearDisk(Floppy* flp) {
	int i;
	for (i = 0; i < 256; i++) flpClearTrack(flp,i);	// all: a disk of 128 cylinders was there
	flp->cyls = 0;
}

void flpFillFields(Floppy* flp,int tr, int flag) {
	flpFillFieldsEx(flp, tr, flag, NULL, NULL, 0);
}

void flpFillFieldsEx(Floppy* flp, int tr, int flag, const int* npos, const unsigned char* nsz, int nn) {
	int i, bcnt = 0;
	int k = 0;		// the next of npos[]
	unsigned char fld = 0;
	unsigned char* cpos = flp->data[tr].byte;
	unsigned char* bpos = cpos;
	unsigned short crc;
	unsigned char scn = 0;		// sector number (1+)
	unsigned char sct = 1;		// sector size code
	if (tr > 255) return;
	flp_track_written(flp, tr);	// the track is laid out anew
	for (i = 0; i < 256; i++) {
		flp->data[tr].map[i] = 0;
	}
	for (i = 0; i < flp->trklen; i++) {
		flp->data[tr].field[i] = fld;
		fld &= 0x0f;		// reset flags
		if (flag & 1) {
			if ((fld == 0) || (fld == 0x0f)) {
					if ((*bpos) == 0xf5) *bpos = 0xa1;
					if ((*bpos) == 0xf6) *bpos = 0xc2;
			}
		}
		if (bcnt > 0) {
			bcnt--;
			if (bcnt==0) {
				if (fld < 4) {
					if (flag & 1) {
						cpos -= 3;		// including a1,a1,a1
						crc = getCrc(cpos, bpos - cpos + 1);
						*(bpos + 1) = ((crc & 0xff00) >> 8);
						*(bpos + 2) = (crc & 0xff);
					}
					fld = 4;
					bcnt = 2;
				} else {
					fld = 0;
				}
			}
		} else {					// TODO: find A1 here, then skip until !A1, this byte will be marker
			if (flp->data[tr].byte[i] == 0xa1) {
				if (fld == 0) {
					flp->data[tr].field[i] = 0x80;
				}
				fld = 0x0f;
			} else {
				if (fld == 0x0f) {
					switch (flp->data[tr].byte[i] & 0xfe) {
						case 0xfe:			// fe/ff : IDAM, head
							cpos = bpos;
							fld = 0x01;
							bcnt = 4;
							scn = flp->data[tr].byte[i+3];
							sct = flp->data[tr].byte[i+4];
							break;
						// case 0xfc:			// fc/fd : IAM, index marker
						//	break
						case 0xfa:			// fa/fb : DAM, data
						case 0xf8:			// f8/f9 : DDAM, deleted data
							cpos = bpos;
							fld = ((flp->data[tr].byte[i] & 0xfe) == 0xfa) ? 0x02 : 0x03;
							while ((k < nn) && (npos[k] < i)) k++;
							if ((k < nn) && (npos[k] == i)) {
								bcnt = (128 << (nsz[k] & 3));	// no ID: no sector to map
								k++;
							} else {
								bcnt = (128 << (sct & 3));
								if (scn > 0) {
									flp->data[tr].map[scn] = i + 1;
									scn = 0;
								}
							}
							break;
						default:
							fld = 0;
							break;

					}
				}
			}
		}
		bpos++;
	}
}

#define BOOT_FAR_CYL	85		// past an 80 cylinder image, before a drive's stop
#define BOOT_FAR_IV	8		// not the setting: a netplay session's sides may differ in it

// Sectors 10-16 of side 0 of track 0, the disk's own but for these bytes
static int boot_near(Floppy* flp, const unsigned char* data, int secs) {
	if (secs > 7) return 0;
	flpTrack* t = flp->bootTrk;
	*t = flp->data[0];
	t->weak = NULL;			// the disk's, and it may free them
	t->nweak = 0;
	t->raw = NULL;
	t->rawlen = 0;
	for (int i = 0; i < secs; i++) {
		int pos = t->map[10 + i];
		if ((pos < 4) || (pos + 258 > flp->trklen) || ((t->field[pos + 255] & 0x0e) != 0x02)) return 0;
		// of 256 bytes: the CRC is next, by its field or, in an HFE with none for it, by its value
		if (((t->field[pos + 256] & 0x0f) != 0x04)
				&& (getCrc(t->byte + pos - 4, 260) != ((t->byte[pos + 256] << 8) | t->byte[pos + 257]))) return 0;
		memcpy(t->byte + pos, data + i * 256, 256);
		unsigned short crc = getCrc(t->byte + pos - 4, 260);
		t->byte[pos + 256] = crc >> 8;
		t->byte[pos + 257] = crc & 0xff;
	}
	return 1;
}

static int boot_far(Floppy* flp, const unsigned char* data, int secs) {
	if ((secs > 32) || flp_wide(flp) || !flp->trk80 || !flp->doubleSide) return 0;
	char* img = (char*)calloc(32, 256);
	if (!img) return 0;
	memcpy(img, data, secs * 256);
	Floppy tmp;
	memset(&tmp, 0, sizeof(tmp));
	tmp.trklen = flp->trklen;
	tmp.data = flp->bootTrk;
	memset(tmp.data, 0, 2 * sizeof(flpTrack));
	int ok = 1;
	for (int i = 0; ok && (i < 2); i++) {
		ok = format_trk(BOOT_FAR_CYL * 2 + i, 16, 256, tmp.trklen, img + i * 0x1000, tmp.data[i].byte, BOOT_FAR_IV);
		if (ok) flpFillFields(&tmp, i, 0);
	}
	free(img);
	return ok;
}

// A boot file for the controller to read once, the disk left as it is. dside: the DOS takes the
// disk for a two-sided one, as a far place needs
int flp_boot_show(Floppy* flp, const unsigned char* data, int secs, int twice, int dside) {
	if (!flp->insert || (secs < 1)) return -1;
	if (!flp->bootTrk) flp->bootTrk = (flpTrack*)malloc(2 * sizeof(flpTrack));
	if (!flp->bootTrk) return -1;
	int far = !boot_near(flp, data, secs);
	if (far && (!dside || !boot_far(flp, data, secs))) return -1;
	flp->bootSecs = secs;
	flp->bootCyl = far ? BOOT_FAR_CYL : 0;
	flp->bootGen = flp->gen;
	flp->bootLeft = far ? ~0u : ((1u << secs) - 1) << 9;
	flp->bootTwice = (!far && (twice >= 0) && (twice < secs)) ? (1u << (9 + twice)) : 0;
	return far ? (BOOT_FAR_CYL * 2) << 8 : 9;
}

const unsigned char* flp_boot_sector(const Floppy* flp, int n) {
	const flpTrack* t = &flp->bootTrk[flp->bootCyl ? n >> 4 : 0];
	return t->byte + t->map[flp->bootCyl ? 1 + (n & 15) : 10 + n];
}

int flp_boot_put(Floppy* flp, const unsigned char* data, int secs, int cyl, unsigned left, unsigned twice) {
	if (cyl && (cyl != BOOT_FAR_CYL)) return 0;
	if (flp_boot_show(flp, data, secs, -1, cyl != 0) < 0) return 0;
	flp->bootLeft = (flp->bootCyl == cyl) ? (cyl ? ~0u : left & flp->bootLeft) : 0;
	flp->bootTwice = cyl ? 0 : twice & flp->bootLeft;
	return flp->bootLeft != 0;
}

void flp_boot_read(Floppy* flp, int hd, int sec) {
	if (!flp->bootLeft || (flp->trk != flp->bootCyl)) return;
	if (flp->bootCyl) return;		// until the head leaves: TR-DOS reads one past a program's end
	if (hd) {
		flp->bootLeft = 0;		// on to the disk's other side
	} else if ((sec > 0) && (sec < 17)) {
		unsigned bit = 1u << (sec - 1);
		if (!(flp->bootTwice & bit)) flp->bootLeft &= ~bit;
		flp->bootTwice &= ~bit;
	}
}

int flp_own_kind(const Floppy* flp) {
	if (flp->own != FLP_OWN_LIVE) return flp->ownKind;
	return (flp->trk80 ? FLP_80 : 0) | (flp->doubleSide ? FLP_DS : 0) | (flp->protect ? FLP_RO : 0);
}

void flp_set_kind(Floppy* flp, int kind) {
	flp->trk80 = (kind & FLP_80) ? 1 : 0;
	flp->doubleSide = (kind & FLP_DS) ? 1 : 0;
	flp->protect = (kind & FLP_RO) ? 1 : 0;
}

void flp_user_kind(Floppy* flp, int mask, int kind) {
	if (mask & FLP_80) flp->trk80 = (kind & FLP_80) ? 1 : 0;
	if (mask & FLP_DS) flp->doubleSide = (kind & FLP_DS) ? 1 : 0;
	if (mask & FLP_RO) flp->protect = (kind & FLP_RO) ? 1 : 0;
	flp->ownKind = (flp->ownKind & ~mask) | (kind & mask);
}

void flp_own_keep(Floppy* flp) {
	flp->ownKind = flp_own_kind(flp);
	flp->own = FLP_OWN_HELD;
}

static void flp_own_back(Floppy* flp) {
	if (flp->own != FLP_OWN_NEXT) return;
	flp_set_kind(flp, flp->ownKind);
	flp->own = FLP_OWN_LIVE;
}

void flp_own_end(Floppy* flp) {
	if (flp->own != FLP_OWN_HELD) return;
	flp->own = FLP_OWN_NEXT;
	if (!flp->insert) flp_own_back(flp);
}

// if path is NULL, insert new unformatted disk
// for uPD765: RDY state changed -> interrupt
void flp_insert(Floppy* flp, const char* path) {
	flp_own_back(flp);
	flp->xirq(IRQ_FDD_RDY, flp->xptr);	// rdy 1->0
	flp->insert = 1;
	flp->door = 0;
	flp->dwait = 5e8;	// door will be closing after .5 sec
	flp->changed = 0;
	flp->bootLeft = 0;
	flp->wcyls = 0;
	flp->hfe = 0;		// an HFE reader says so after this
	memset(flp->hfeHead, 0, sizeof(flp->hfeHead));
	if (!path) flpClearDisk(flp);
	flp_set_path(flp, path);
}

// A disk read into a Floppy of its own goes into the drive, as flp_insert puts one
// in: its tracks and name by pointer, the drive's head, motor and sides as they
// are. What the drive held goes back in disk, to be freed away from the emulation.
void flp_take_disk(Floppy* flp, Floppy* disk) {
	flp_own_back(flp);
	flpTrack* data = flp->data;
	char* path = flp->path;
	flp->data = disk->data;
	flp->path = disk->path;
	flp->gen = ++flp_gen;
	flp->file = disk->file;
	disk->data = data;
	disk->path = path;
	int cyls = flp->cyls;
	flp->cyls = disk->cyls;
	disk->cyls = cyls;
	flp->wcyls = disk->wcyls;
	int hfe = flp->hfe;
	flp->hfe = disk->hfe;
	disk->hfe = hfe;
	unsigned char head[sizeof(flp->hfeHead)];
	memcpy(head, flp->hfeHead, sizeof(head));
	memcpy(flp->hfeHead, disk->hfeHead, sizeof(head));
	memcpy(disk->hfeHead, head, sizeof(head));
	flp->trklen = disk->trklen;
	flp->protect = disk->protect;
	flp->xirq(IRQ_FDD_RDY, flp->xptr);	// rdy 1->0
	flp->insert = 1;
	flp->door = 0;
	flp->dwait = 5e8;	// door will be closing after .5 sec
	flp->changed = disk->changed;
	flp->bootLeft = 0;
}

// The door opened or shut by hand on the disk in, which stays: open, the drive is as
// one with no disk to the controller (no index, nothing read). An insert's own shut,
// still to come, is called off by either.
void flp_door(Floppy* flp, int open) {
	if (!flp->insert) return;
	flp->dwait = 0;
	if (flp->door == !open) return;
	flp->door = !open;
	flp->xirq(IRQ_FDD_RDY, flp->xptr);
}

// open by hand: not an insert's door still to shut
int flp_door_open(Floppy* flp) {
	return flp->insert && !flp->door && (flp->dwait <= 0);
}

// A drive that is not there has no sensor either: a restore steps out until
// the controller gives up, which is how software finds a drive missing.
int flp_trk0(Floppy* flp) {
	return flp->fitted && (flp->trk == 0);
}

void flp_eject(Floppy* flp) {
	flp_set_path(flp, NULL);
	flp->cyls = 0;
	flp->wcyls = 0;
	flp->hfe = 0;
	memset(flp->hfeHead, 0, sizeof(flp->hfeHead));
	flp->xirq(IRQ_FDD_RDY, flp->xptr);	// rdy 1->0
	flp->door = 0;
	flp->insert = 0;
	flp->dwait = 5e8;
	flp->bootLeft = 0;
	flp_own_back(flp);
}

void flpGetTrack(Floppy* flp,int tr,unsigned char* dst) {
	memcpy(dst,flp->data[tr].byte,flp->trklen);
}

void flpGetTrackFields(Floppy* flp,int tr,unsigned char* dst) {
	memcpy(dst,flp->data[tr].field,flp->trklen);
}

void flpPutTrack(Floppy* flp,int tr,unsigned char* src,int len) {
	flpClearTrack(flp,tr);
	memcpy(flp->data[tr].byte,src,len);
	flpFillFields(flp,tr,0);
}

static void flp_no_irq(int id, void* p) {}

Floppy* flp_spare(void) {
	Floppy* flp = flpCreate(0, flp_no_irq, NULL);
	if (!flp->data) {
		free(flp);
		return NULL;
	}
	memset(flp->data, 0, 256 * sizeof(flpTrack));	// its pages are there before the copy, which holds the machine
	return flp;
}

int flp_copy_to(Floppy* flp, const Floppy* src) {
	flpTrack* data = flp->data;
	// the disk's own, not the drive's
	flp->trk80 = src->trk80;
	flp->doubleSide = src->doubleSide;
	flp->insert = src->insert;
	flp->protect = src->protect;
	flp->trklen = src->trklen;
	flp->cyls = src->cyls;
	flp->wcyls = src->wcyls;
	flp->hfe = src->hfe;
	memcpy(flp->hfeHead, src->hfeHead, sizeof(flp->hfeHead));
	flp->path = src->path ? strdup(src->path) : NULL;
	for (int i = 0; i < 256; i++) {
		const flpTrack* t = &src->data[i];
		memcpy(data[i].byte, t->byte, src->trklen);
		memcpy(data[i].field, t->field, src->trklen);
		memcpy(data[i].map, t->map, sizeof(t->map));
		for (int k = 0; k < t->nweak; k++)
			flp_add_weak(flp, i, t->weak[k].pos, t->weak[k].len, t->weak[k].copies, t->weak[k].data, t->weak[k].made);
		if (t->raw) flp_keep_raw(flp, i, t->raw, t->rawlen, t->rawfmt);
		if ((data[i].nweak != t->nweak) || (t->raw && !data[i].raw)) return 0;
	}
	return 1;
}

// an ID or a sector's data on a track, for comparing two
typedef struct {
	unsigned id;		// its ID's sum
	unsigned sum;
	int kind;		// the field: 1 an ID, 2 data, 3 deleted data
	int len;
	int crc;		// good
} flpPart;

#define FLP_PARTS	512

// buf: room for the track twice over, as a sector may run past the index
static int flp_parts(Floppy* flp, int tr, int heads, flpPart* p, unsigned char* buf) {
	const flpTrack* t = &flp->data[tr];
	const int len = flp->trklen;
	int n = 0;
	int nom = len;		// the sector's length, as the ID before says: a reader may run its field into the gap
	unsigned id = 0;
	memcpy(buf, t->byte, len);
	memcpy(buf + len, t->byte, len);
	for (int i = 0; (i < len) && (n < FLP_PARTS); i++) {
		int k = t->field[i] & 0x0f;
		if ((k < 1) || (k > 3) || (k == (t->field[i ? i - 1 : len - 1] & 0x0f))) continue;
		int size = 1;
		while ((size < len) && ((t->field[(i + size) % len] & 0x0f) == k)) size++;
		if ((k != 1) && (size > nom)) size = nom;
		const int at = (i < 4) ? i + len : i;		// the mark before it
		flpPart* x = &p[n];
		memset(x, 0, sizeof(*x));
		// as the controllers take it: the field stays what it was under a new mark
		x->kind = (k == 1) ? 1 : ((buf[at - 1] & 0xfe) == 0xf8) ? 3 : 2;
		x->len = size;
		if (at + size + 2 <= len * 2)
			x->crc = getCrc(buf + at - 4, size + 4) == ((buf[at + size] << 8) | buf[at + size + 1]);
		x->sum = 2166136261u;
		for (int j = 0; j < size; j++) {
			if ((k == 1) && (j == 1) && !heads) continue;
			x->sum = (x->sum ^ t->byte[(i + j) % len]) * 16777619u;
		}
		if (k == 1) {
			id = x->sum;
			nom = flp_seclen(t->byte[(i + 3) % len]);
		}
		x->id = id;
		n++;
	}
	return n;
}

static int flp_part_cmp(const void* a, const void* b) {
	return memcmp(a, b, sizeof(flpPart));
}

int flp_same_sectors(Floppy* a, Floppy* b, int heads) {
	const int len = (a->trklen > b->trklen) ? a->trklen : b->trklen;
	flpPart* p = (flpPart*)malloc(2 * FLP_PARTS * sizeof(flpPart));
	unsigned char* buf = (unsigned char*)malloc(len * 2);
	const int tracks = flp_save_cyls(a) * 2;	// past them a reader lays out empty ones, each as many as it likes
	int same = p && buf;
	for (int tr = 0; same && (tr < tracks); tr++) {
		flpPart* q = p + FLP_PARTS;
		int n = flp_parts(a, tr, heads, p, buf);
		same = (n == flp_parts(b, tr, heads, q, buf)) && (a->data[tr].nweak == b->data[tr].nweak);
		if (!same) break;
		qsort(p, n, sizeof(flpPart), flp_part_cmp);
		qsort(q, n, sizeof(flpPart), flp_part_cmp);
		same = !memcmp(p, q, n * sizeof(flpPart));
	}
	free(buf);
	free(p);
	return same;
}
