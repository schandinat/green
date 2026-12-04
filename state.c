/* green - the PDF reader
 * Copyright (C) 2009 Florian Tobias Schandinat
 *
 * state.c: persistent settings (dark mode, background colour) and per-file
 * reading progress. Added for the Miyoo Mini build.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "green.h"


/*
 * Where state lives: $GREEN_STATE_DIR if set, otherwise $HOME/.green.
 * If neither is usable, persistence is silently disabled.
 *
 *   settings.conf   dark=0|1 and background=-1..3
 *   progress2.tsv    one tab separated line per document, most recent first:
 *                   path size page xoffset yoffset finescale fit rotation mirrored
 */
#define MAX_PROGRESS_ENTRIES	64
#define LINE_SIZE		(PATH_MAX + 256)


const Green_RGBA	green_bg_presets[GREEN_BG_PRESETS] =
{
	{ 0x00, 0x00, 0x00, 0xFF },	/* black */
	{ 0x20, 0x20, 0x20, 0xFF },	/* dark grey */
	{ 0x80, 0x80, 0x80, 0xFF },	/* grey */
	{ 0xFF, 0xFF, 0xFF, 0xFF },	/* white */
};


static int	MakeDirs( const char *path )
{
	char	*tmp = strdup( path ), *p;
	int	res = 0;

	if (!tmp)
		return -1;

	for (p = tmp + 1; *p; p++)
	{
		if (*p != '/')
			continue;

		*p = 0;
		if (mkdir( tmp, 0755 ) && errno != EEXIST)
		{
			res = -1;
			break;
		}

		*p = '/';
	}

	if (!res && mkdir( tmp, 0755 ) && errno != EEXIST)
		res = -1;

	free( tmp );
	return res;
}

static char*	StatePath( Green_RTD *rtd, const char *name, const char *suffix )
{
	char	*path = malloc( strlen( rtd->state_dir ) + strlen( name ) + strlen( suffix ) + 2 );

	if (path)
		sprintf( path, "%s/%s%s", rtd->state_dir, name, suffix );

	return path;
}

/* Write to NAME.tmp, flush it to the card, then rename over NAME. */
static FILE*	BeginWrite( Green_RTD *rtd, const char *name, char **final, char **tmp )
{
	FILE	*file;

	*final = StatePath( rtd, name, "" );
	*tmp = StatePath( rtd, name, ".tmp" );
	if (!*final || !*tmp || !(file = fopen( *tmp, "w" )))
	{
		free( *final );
		free( *tmp );
		*final = *tmp = NULL;
		return NULL;
	}

	return file;
}

static int	EndWrite( FILE *file, char *final, char *tmp, int ok )
{
	if (ok)
	{
		fflush( file );
		fsync( fileno( file ) );
	}

	if (fclose( file ))
		ok = 0;

	if (ok && rename( tmp, final ))
		ok = 0;

	if (!ok)
		unlink( tmp );

	free( final );
	free( tmp );
	return ok ? 0 : -1;
}


void	Green_ApplyBackground( Green_RTD *rtd )
{
	if (rtd->bg_index >= 0 && rtd->bg_index < GREEN_BG_PRESETS)
		rtd->c_background = green_bg_presets[rtd->bg_index];
	else
		rtd->c_background = rtd->c_bg_default;
}

void	Green_SettingsSave( Green_RTD *rtd )
{
	FILE	*file;
	char	*final, *tmp;
	int	ok;

	if (!rtd->state_dir || !(file = BeginWrite( rtd, "settings.conf", &final, &tmp )))
		return;

	ok = fprintf( file, "dark=%d\nbackground=%d\n", rtd->dark ? 1 : 0, rtd->bg_index ) > 0;
	EndWrite( file, final, tmp, ok );
	return;
}

void	Green_ToggleDark( Green_RTD *rtd )
{
	rtd->dark = !rtd->dark;
	Green_SettingsSave( rtd );
}

void	Green_CycleBackground( Green_RTD *rtd )
{
	/* default -> each preset in turn -> back to default */
	rtd->bg_index = rtd->bg_index >= GREEN_BG_PRESETS - 1 ? -1 : rtd->bg_index + 1;
	Green_ApplyBackground( rtd );
	Green_SettingsSave( rtd );
}

void	Green_StateInit( Green_RTD *rtd )
{
	const char	*dir = getenv( "GREEN_STATE_DIR" ), *home;
	char	*buf = NULL, line[128];
	FILE	*file;
	int	value;

	rtd->c_bg_default = rtd->c_background;
	rtd->dark = 0;
	rtd->bg_index = -1;
	rtd->state_dir = NULL;
	rtd->progress_dirty = 0;
	rtd->progress_changed = 0;

	if (!dir || !*dir)
	{
		home = getenv( "HOME" );
		if (!home || !*home || !(buf = malloc( strlen( home ) + 8 )))
			return;

		sprintf( buf, "%s/.green", home );
		dir = buf;
	}

	if (MakeDirs( dir ) || !(rtd->state_dir = strdup( dir )))
		rtd->state_dir = NULL;

	free( buf );
	if (!rtd->state_dir)
		return;

	buf = StatePath( rtd, "settings.conf", "" );
	file = buf ? fopen( buf, "r" ) : NULL;
	free( buf );
	if (!file)
		return;

	while (fgets( line, sizeof( line ), file ))
	{
		if (sscanf( line, "dark=%d", &value ) == 1)
			rtd->dark = value ? 1 : 0;
		else if (sscanf( line, "background=%d", &value ) == 1)
			rtd->bg_index = (value >= 0 && value < GREEN_BG_PRESETS) ? value : -1;
	}

	fclose( file );
	Green_ApplyBackground( rtd );
	return;
}


/* Identify a document by its real path and size. */
static int	DocKey( Green_Document *doc, char *path, long *size )
{
	struct stat	st;
	const char	*file = doc->uri;

	if (strncmp( file, "file:", 5 ))
		return -1;

	file += 5;
	if (!realpath( file, path ))
	{
		if (strlen( file ) >= PATH_MAX)
			return -1;

		strcpy( path, file );
	}

	if (stat( path, &st ) || strpbrk( path, "\t\r\n" ))
		return -1;

	*size = (long)st.st_size;
	return 0;
}

void	Green_ProgressRestore( Green_RTD *rtd, Green_Document *doc )
{
	char	key[PATH_MAX], *line, *name;
	long	size, saved_size;
	size_t	len;
	FILE	*file;
	int	page, xoff, yoff, fit, rotation, mirrored;
	double	finescale;

	if (!rtd->state_dir || DocKey( doc, key, &size ))
		return;

	name = StatePath( rtd, "progress2.tsv", "" );
	file = name ? fopen( name, "r" ) : NULL;
	free( name );
	if (!file)
		return;

	line = malloc( LINE_SIZE );
	if (!line)
	{
		fclose( file );
		return;
	}

	len = strlen( key );
	while (fgets( line, LINE_SIZE, file ))
	{
		if (strncmp( line, key, len ) || line[len] != '\t')
			continue;

		if (sscanf( line + len + 1, "%ld\t%d\t%d\t%d\t%lf\t%d\t%d\t%d",
			&saved_size, &page, &xoff, &yoff, &finescale, &fit, &rotation, &mirrored ) != 8)
			break;

		/* ignore the record if the file changed or the values are implausible */
		if (saved_size != size
			|| page < 0 || page >= doc->page_count
			|| xoff < 0 || yoff < 0
			|| !(finescale >= 0.05 && finescale <= 50)
			|| fit < NATURAL || fit > PAGE
			|| rotation < 0 || rotation > 3
			|| mirrored < 0 || mirrored > 1)
			break;

		doc->page_cur = page;
		doc->xoffset = xoff;
		doc->yoffset = yoff;
		doc->finescale = finescale;
		doc->fit_method = (Green_FitMethod)fit;
		doc->rotation = rotation;
		doc->mirrored = mirrored;
		break;
	}

	free( line );
	fclose( file );
	return;
}

void	Green_ProgressSave( Green_RTD *rtd, Green_Document *doc )
{
	char	key[PATH_MAX], *line, *final, *tmp, *old_name;
	long	size;
	size_t	len;
	FILE	*file, *old;
	int	kept = 1, ok;

	if (!rtd->state_dir || !doc || DocKey( doc, key, &size ))
		return;

	if (!(file = BeginWrite( rtd, "progress2.tsv", &final, &tmp )))
		return;

	ok = fprintf( file, "%s\t%ld\t%d\t%d\t%d\t%.6f\t%d\t%d\t%d\n",
		key, size, doc->page_cur, doc->xoffset, doc->yoffset, doc->finescale,
		(int)doc->fit_method, doc->rotation, doc->mirrored ? 1 : 0 ) > 0;

	/* append the other documents' records, dropping any older one for this file */
	old_name = StatePath( rtd, "progress2.tsv", "" );
	old = (ok && old_name) ? fopen( old_name, "r" ) : NULL;
	free( old_name );
	line = old ? malloc( LINE_SIZE ) : NULL;
	if (line)
	{
		len = strlen( key );
		while (ok && kept < MAX_PROGRESS_ENTRIES && fgets( line, LINE_SIZE, old ))
		{
			if (!strchr( line, '\n' ) || (!strncmp( line, key, len ) && line[len] == '\t'))
				continue;

			ok = fputs( line, file ) >= 0;
			kept++;
		}
	}

	free( line );
	if (old)
		fclose( old );

	EndWrite( file, final, tmp, ok );
	return;
}
