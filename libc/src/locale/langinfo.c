/* aixlibc: nl_langinfo with AIX's item numbers (sysroot/abi/macros.facts:
 * D_T_FMT 1 ... NOEXPR 62). Strings are the POSIX locale's; CODESET follows
 * the LC_CTYPE character map ("ISO8859-1" for C, as on AIX, or "UTF-8"). */
#include <locale.h>
#include <langinfo.h>
#include "locale_impl.h"

static const char *const c_items[63] = {
	[D_T_FMT] = "%a %b %e %T %Y", [D_FMT] = "%m/%d/%y", [T_FMT] = "%H:%M:%S",
	[AM_STR] = "AM", [PM_STR] = "PM",
	[ABDAY_1] = "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
	[DAY_1] = "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
	[ABMON_1] = "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
	[MON_1] = "January", "February", "March", "April", "May", "June", "July", "August",
	"September", "October", "November", "December",
	[RADIXCHAR] = ".", [THOUSEP] = "", [46] = "yes", [47] = "no", /* YESSTR, NOSTR */ [CRNCYSTR] = "",
	[T_FMT_AMPM] = "%I:%M:%S %p", [ERA] = "", [ERA_D_FMT] = "", [ERA_D_T_FMT] = "",
	[ERA_T_FMT] = "", [ALT_DIGITS] = "", [YESEXPR] = "^[yY]", [NOEXPR] = "^[nN]",
};

char *__nl_langinfo_l(nl_item item, locale_t loc)
{
	if (item == CODESET)
		return loc->cat[LC_CTYPE] ? "UTF-8" : "ISO8859-1";
	if (item >= 0x10000)     /* musl-internal _NL_LOCALE_NAME(cat) */
		return "C";
	if (item < 0 || item >= 63 || !c_items[item])
		return "";
	return (char *)c_items[item];
}

char *__nl_langinfo(nl_item item)
{
	return __nl_langinfo_l(item, CURRENT_LOCALE);
}

weak_alias(__nl_langinfo_l, nl_langinfo_l);
weak_alias(__nl_langinfo, nl_langinfo);
