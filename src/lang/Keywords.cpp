#include "lang/Keywords.h"

namespace kw {

const char* const javaWords =
    "abstract assert boolean break byte case catch char class const continue default do double else enum "
    "extends final finally float for goto if implements import instanceof int interface long native new "
    "package private protected public return short static strictfp super switch synchronized this throw "
    "throws transient try void volatile while true false null var record yield sealed permits";

const char* const javaTypes =
    "String Object Integer Long Double Float Boolean Character Byte Short Number Math System List ArrayList "
    "LinkedList Map HashMap TreeMap LinkedHashMap Set HashSet TreeSet Optional Stream Collectors Arrays "
    "Collections Scanner Exception RuntimeException IllegalArgumentException IllegalStateException "
    "IOException Thread Runnable StringBuilder Iterable Iterator Comparable Comparator Override Deprecated "
    "FunctionalInterface SuppressWarnings LocalDate LocalDateTime Duration Path Paths Files Objects Record";

const char* const jsWords =
    "break case catch class const continue debugger default delete do else export extends finally for "
    "function if import in instanceof let new return super switch this throw try typeof var void while with "
    "yield async await of static get set from true false null undefined NaN Infinity";

const char* const jsGlobals =
    "Array Object String Number Boolean Symbol BigInt Math JSON Date RegExp Map Set WeakMap WeakSet Promise "
    "Error TypeError RangeError console window document globalThis process require module exports Buffer "
    "fetch setTimeout setInterval clearTimeout clearInterval Intl Reflect Proxy URL";

const char* const pythonWords =
    "False None True and as assert async await break class continue def del elif else except finally for "
    "from global if import in is lambda nonlocal not or pass raise return try while with yield match case";

const char* const pythonBuiltins =
    "abs all any ascii bin bool breakpoint bytearray bytes callable chr classmethod compile complex delattr "
    "dict dir divmod enumerate eval exec filter float format frozenset getattr globals hasattr hash help hex "
    "id input int isinstance issubclass iter len list locals map max memoryview min next object oct open ord "
    "pow print property range repr reversed round set setattr slice sorted staticmethod str sum super tuple "
    "type vars zip self cls";

const char* const phpWords =
    "__halt_compiler abstract and array as break callable case catch class clone const continue declare "
    "default die do echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile enum eval "
    "exit extends final finally fn for foreach function global goto if implements include include_once "
    "instanceof insteadof interface isset list match namespace new or print private protected public "
    "readonly require require_once return static switch throw trait try unset use var while xor yield true "
    "false null self parent __class__ __dir__ __file__ __function__ __line__ __method__ __namespace__ "
    "__trait__ int string bool float void mixed never iterable object";

const char* const rustWords =
    "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match "
    "mod move mut pub ref return self Self static struct super trait true type unsafe use where while "
    "abstract become box do final macro override priv typeof unsized virtual yield try union";

const char* const rustTypes =
    "bool char i8 i16 i32 i64 i128 isize u8 u16 u32 u64 u128 usize f32 f64 str String Vec Option Some None "
    "Result Ok Err Box Rc Arc RefCell Cell HashMap HashSet BTreeMap BTreeSet VecDeque Path PathBuf";

const char* const mysqlMajor =
    "select from where insert into values update set delete create alter drop table database schema index "
    "view procedure function trigger event join inner left right outer cross natural on using group by "
    "order having limit offset union all distinct as and or not null is in between like regexp exists case "
    "when then else end begin commit rollback start transaction primary key foreign references unique "
    "default auto_increment engine charset collate if replace show describe explain use grant revoke "
    "truncate rename call declare return returns deterministic delimiter while repeat loop leave iterate "
    "handler cursor open fetch close";

const char* const mysqlKeywords =
    "constraint check cascade restrict comment after first column add modify change temporary asc desc "
    "with recursive over partition window rows range true false unsigned zerofill signed";

const char* const mysqlTypes =
    "int integer tinyint smallint mediumint bigint decimal numeric float double real bit bool boolean date "
    "datetime timestamp time year char varchar binary varbinary tinytext text mediumtext longtext blob "
    "mediumblob longblob enum json";

const char* const mysqlFunctions =
    "count sum avg min max concat concat_ws substring substr length char_length upper lower trim ltrim rtrim "
    "now curdate curtime current_timestamp date_format str_to_date datediff date_add date_sub ifnull nullif "
    "coalesce round floor ceil ceiling abs mod rand cast convert group_concat json_extract json_object "
    "json_array uuid last_insert_id row_number rank dense_rank lag lead found_rows";

const char* const pgKeywords =
    "select from where insert into values update set delete create alter drop table database schema index "
    "view materialized function procedure trigger sequence type domain extension join inner left right "
    "full outer cross natural lateral on using group by order having limit offset fetch first next rows "
    "only union intersect except all distinct as and or not null is in between like ilike similar exists "
    "case when then else end begin commit rollback start transaction savepoint primary key foreign "
    "references unique default constraint check cascade restrict returning with recursive over partition "
    "window filter if replace language plpgsql sql returns return declare loop for while foreach exit "
    "continue raise notice exception perform execute grant revoke truncate rename to owner do security "
    "definer invoker volatile stable immutable strict cost add column analyze vacuum explain copy listen "
    "notify asc desc nulls conflict nothing true false";

const char* const pgTypes =
    "integer int int2 int4 int8 smallint bigint serial bigserial smallserial numeric decimal real double "
    "precision float4 float8 money boolean bool char character varchar varying text bytea date time "
    "timestamp timestamptz interval uuid json jsonb xml inet cidr macaddr point line box polygon tsvector "
    "tsquery array record void setof oid regclass";

const char* const pgFunctions =
    "count sum avg min max array_agg string_agg json_agg jsonb_agg coalesce nullif greatest least now "
    "current_date current_time current_timestamp localtimestamp date_trunc extract age to_char to_date "
    "to_timestamp to_number concat concat_ws length lower upper trim btrim ltrim rtrim substring substr "
    "position split_part regexp_replace regexp_matches format abs round ceil floor random gen_random_uuid "
    "generate_series unnest row_number rank dense_rank lag lead first_value last_value jsonb_build_object "
    "json_build_object jsonb_set to_jsonb cast nextval currval setval pg_sleep";

const char* const yamlWords = "true false yes no on off null True False TRUE FALSE Yes No Null NULL ~";

const char* const jsonWords = "true false null";

// Dart 3 / Flutter (lexer Dart Lexilla: primary, secondary, tertiary, type).
const char* const dartPrimary =
    "abstract as assert async await base break case catch class const continue covariant default deferred do "
    "else enum export extends extension external factory final finally for if implements import in interface "
    "is late library mixin new on operator part required rethrow return sealed static switch throw try "
    "typedef var when while with yield";

const char* const dartSecondary = "get set show hide of sync type augment";

const char* const dartTertiary = "true false null this super";

const char* const dartTypes =
    "void dynamic int double num bool String List Map Set Iterable Future FutureOr Stream Object Never Null "
    "Function Record Symbol Type Uri Duration DateTime StringBuffer Exception Error Widget StatelessWidget "
    "StatefulWidget State BuildContext MaterialApp CupertinoApp Scaffold AppBar Text TextStyle Column Row "
    "Stack Container Center Padding EdgeInsets SizedBox Expanded Flexible ListView GridView ElevatedButton "
    "TextButton OutlinedButton IconButton Icon Icons Colors Color Theme ThemeData Navigator MaterialPageRoute "
    "Key GlobalKey ValueKey TextEditingController FutureBuilder StreamBuilder ChangeNotifier";

// Kata kunci + perintah bawaan bash, dan beberapa milik zsh. Lexer-nya hanya mewarnai yang berada di posisi perintah.
const char* const shellWords =
    "if then elif else fi for while until do done case esac in select function time coproc "
    "alias autoload bg bind bindkey break builtin caller cd command compgen complete compopt continue declare "
    "dirs disown echo emulate enable eval exec exit export false fc fg getopts hash help history jobs kill let "
    "local logout mapfile popd print printf pushd pwd read readarray readonly return set setopt shift shopt "
    "source suspend test times trap true type typeset ulimit umask unalias unset unsetopt wait zmodload zstyle";

}  // namespace kw
