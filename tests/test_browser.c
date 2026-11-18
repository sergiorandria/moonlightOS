/* tests/test_browser.c - host tests for the Browser model (gui/browser.h).
 *
 * These cover the rules the display server depends on: URL normalisation,
 * the streaming HTML stripper, word wrap, scroll clamping and the bounded
 * history. The header is transport-free, so the same code runs here and in
 * the GUI ELF. */
#include "../userspace/gui/browser.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c)                                                       \
    do                                                                 \
    {                                                                  \
        if (!(c))                                                      \
        {                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);        \
            failures++;                                                \
        }                                                              \
    } while (0)

static const char *feed_str(br_state *s, const char *p)
{
    while (*p)
        br_feed(s, (uint8_t)*p++);
    br_finish(s);
    return s->text;
}

static int text_has(const char *hay, const char *needle)
{
    return strstr(hay, needle) != NULL;
}

static void test_urls(void)
{
    char out[BR_MAX_URL + 1];
    br_state s;

    CHECK(br_normalize("", out, sizeof(out)) == strlen(BR_HOME_URL));
    CHECK(strcmp(out, BR_HOME_URL) == 0);
    CHECK(br_normalize("   ", out, sizeof(out)) == strlen(BR_HOME_URL));
    CHECK(br_normalize("example.com", out, sizeof(out)) > 7);
    CHECK(strcmp(out, "http://example.com") == 0);
    CHECK(strcmp((br_normalize("https://example.com/x", out, sizeof(out)), out),
                 "https://example.com/x") == 0);
    CHECK(strcmp((br_normalize("  http://a b/c  ", out, sizeof(out)), out),
                 "http://ab/c") == 0);
    CHECK(br_normalize("http://example.com/", out, 8) == 0);

    memset(&s, 0, sizeof(s));
    br_init(&s);
    CHECK(strcmp(s.url, BR_HOME_URL) == 0);
    CHECK(s.url_len == strlen(BR_HOME_URL));
    CHECK(s.text_len > 0);
    CHECK(s.nlines > 0);

    br_url_clear(&s);
    CHECK(s.url_len == 0 && s.url[0] == '\0');
    CHECK(br_url_insert(&s, 'a'));
    CHECK(br_url_insert(&s, 'b'));
    CHECK(br_url_insert(&s, ' ')); /* a search phrase needs its blanks */
    CHECK(br_url_insert(&s, 'c'));
    CHECK(strcmp(s.url, "ab c") == 0);
    CHECK(br_url_backspace(&s));
    CHECK(strcmp(s.url, "ab ") == 0);
    CHECK(br_url_backspace(&s));
    CHECK(strcmp(s.url, "ab") == 0);
    CHECK(br_url_backspace(&s));
    CHECK(strcmp(s.url, "a") == 0);
    CHECK(br_url_backspace(&s));
    CHECK(!br_url_backspace(&s));
    while (br_url_insert(&s, 'x'))
        ;
    CHECK(s.url_len == BR_MAX_URL);
    CHECK(!br_url_insert(&s, 'y'));

    /* browser_go() normalises the box in place: br_url_set(&s, s.url).
     * Before the input was copied out first, out[0] = '\0' wiped it and
     * every typed address silently resolved to the start page. */
    br_url_clear(&s);
    for (const char *p = "example.com/x"; *p; p++)
        CHECK(br_url_insert(&s, *p));
    br_url_set(&s, s.url);
    CHECK(strcmp(s.url, "http://example.com/x") == 0);
    CHECK(s.url_len == strlen(s.url));
    br_url_clear(&s);
    for (const char *p = "moonlight os"; *p; p++)
        CHECK(br_url_insert(&s, *p));
    br_url_set(&s, s.url);
    CHECK(strcmp(s.url, BR_SEARCH_URL "moonlight+os") == 0);
    CHECK(s.url_len == strlen(s.url));
}

/* The address bar is the browser's only input, so a phrase that is not an
 * address has to become a search: "moonlight os" is not a host, and letting
 * it reach the proxy as http://moonlightos would be a DNS failure. */
static void test_search(void)
{
    char out[BR_MAX_URL + 1];
    char q[80];
    uint16_t n;
    size_t i;

    CHECK(br_url_ok_char(' '));
    CHECK(br_url_ok_char('~'));
    CHECK(!br_url_ok_char('\t'));
    CHECK(!br_url_ok_char(31));

    CHECK(br_is_host("example.com"));
    CHECK(br_is_host("example.com/path"));
    CHECK(!br_is_host("moonlightos"));
    CHECK(!br_is_host("moonlight os"));
    CHECK(!br_is_host("http://example.com/x")); /* the scheme is seen first */

    CHECK(strcmp((br_normalize("moonlight os", out, sizeof(out)), out),
                 BR_SEARCH_URL "moonlight+os") == 0);
    /* Blanks at either end are not part of the query. */
    CHECK(strcmp((br_normalize("   moonlight os   ", out, sizeof(out)), out),
                 BR_SEARCH_URL "moonlight+os") == 0);
    /* Reserved characters are escaped, not sent raw. */
    CHECK(strcmp((br_normalize("a&b=c", out, sizeof(out)), out),
                 BR_SEARCH_URL "a%26b%3Dc") == 0);
    /* An explicit search URL is already an address: unchanged. */
    CHECK(strcmp((br_normalize(BR_SEARCH_URL "moonlightos", out, sizeof(out)), out),
                 BR_SEARCH_URL "moonlightos") == 0);
    /* A phrase that is only blanks stays the start page. */
    CHECK(strcmp((br_normalize("  \t  ", out, sizeof(out)), out), BR_HOME_URL) == 0);

    /* A long query fills the box and stops on a whole escape. */
    memset(q, '&', sizeof(q) - 1);
    q[sizeof(q) - 1] = '\0';
    n = br_search_url(q, out, sizeof(out));
    CHECK(n <= BR_MAX_URL);
    CHECK(n == strlen(out));
    CHECK(strncmp(out, BR_SEARCH_URL, strlen(BR_SEARCH_URL)) == 0);
    for (i = strlen(BR_SEARCH_URL); i < n; i++)
    {
        if (out[i] == '%')
        {
            CHECK(i + 2u < n);
            CHECK(isxdigit((unsigned char)out[i + 1u]));
            CHECK(isxdigit((unsigned char)out[i + 2u]));
            i += 2u;
        }
    }
}

/* A fetch starts a new document. The tunnel resets the model on the first
 * payload frame; without that a page was appended below the one already on
 * screen, so a 24 KB results page landed off the bottom and the reader kept
 * seeing the start page. */
static void test_document_replace(void)
{
    static const char first[] = "<html><body><p>Alpha page text</p></body></html>";
    static const char second[] = "<html><body><p>Beta results text</p></body></html>";
    br_state s;
    const char *p;

    br_init(&s);
    br_text_reset(&s);
    for (p = first; *p != '\0'; p++)
        br_feed(&s, (uint8_t)*p);
    br_finish(&s);
    CHECK(strstr(s.text, "Alpha page text") != NULL);
    CHECK(s.nlines == 1);

    br_text_reset(&s);
    for (p = second; *p != '\0'; p++)
        br_feed(&s, (uint8_t)*p);
    br_finish(&s);
    CHECK(strstr(s.text, "Alpha") == NULL);
    CHECK(strstr(s.text, "Beta results text") != NULL);
    CHECK(s.nlines == 1);
}

static void test_entities(void)
{
    br_state s;
    memset(&s, 0, sizeof(s));
    br_text_reset(&s);
    feed_str(&s, "AT&amp;T &lt;x&gt; &#65; &#x42; &quot;q&quot; &apos;a&apos; a&nbsp;b");
    CHECK(strcmp(s.text, "AT&T <x> A B \"q\" 'a' a b") == 0);

    br_text_reset(&s);
    feed_str(&s, "x &bogus; y");
    CHECK(strcmp(s.text, "x &bogus; y") == 0);

    br_text_reset(&s);
    feed_str(&s, "tail &amp");
    CHECK(strcmp(s.text, "tail &amp") == 0);
}

static void test_tags(void)
{
    br_state s;
    memset(&s, 0, sizeof(s));
    br_text_reset(&s);
    feed_str(&s, "<html><head><title>T</title></head><body>"
                 "<p>Hello <b>world</b></p><script>bad()</script>"
                 "<style>.x{color:red}</style><p>Bye</p></body></html>");
    CHECK(text_has(s.text, "Hello world"));
    CHECK(text_has(s.text, "Bye"));
    CHECK(!text_has(s.text, "bad()"));
    CHECK(!text_has(s.text, ".x{color:red}"));
    CHECK(!text_has(s.text, "<"));
    CHECK(!text_has(s.text, ">"));
    CHECK(s.text_len > 0 && s.nlines > 0);

    br_text_reset(&s);
    feed_str(&s, "a<br>b");
    CHECK(strcmp(s.text, "a\nb") == 0);

    br_text_reset(&s);
    feed_str(&s, "  lots \n\t of   space  ");
    CHECK(strcmp(s.text, "lots of space") == 0 || strcmp(s.text, "lots of space ") == 0);

    br_text_reset(&s);
    feed_str(&s, "<p></p><p></p>x");
    CHECK(strcmp(s.text, "x") == 0);

    br_text_reset(&s);
    feed_str(&s, "<IMG SRC=x><BR/>after");
    CHECK(strcmp(s.text, "after") == 0);
}

static void test_wrap(void)
{
    br_state s;
    char page[401];
    memset(&s, 0, sizeof(s));
    br_text_reset(&s);
    memset(page, 'a', 400);
    page[400] = '\0';
    feed_str(&s, page);
    CHECK(s.nlines >= 9);
    CHECK(s.line_len[0] == BR_COLS);
    CHECK(s.line_len[1] == BR_COLS);
    CHECK(br_line(&s, 0) == s.text);
    CHECK(br_line_len(&s, 0) == BR_COLS);

    br_text_reset(&s);
    feed_str(&s, "one two three");
    CHECK(s.nlines == 1 && s.line_len[0] == 13);
    CHECK(strncmp(br_line(&s, 0), "one two three", 13) == 0);
    CHECK(br_line(&s, 1) == NULL);

    br_text_reset(&s);
    feed_str(&s, "alpha<p><p>beta");
    CHECK(s.nlines >= 3);
    CHECK(strncmp(br_line(&s, 0), "alpha", 5) == 0);
    CHECK(br_line_len(&s, 1) == 0); /* the blank line is real */
    CHECK(strncmp(br_line(&s, 2), "beta", 4) == 0);

    br_text_reset(&s);
    feed_str(&s, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa b");
    /* The long first word is split at the column, not pushed off the page. */
    CHECK(s.line_len[0] == BR_COLS);
}

static void test_scroll_back(void)
{
    br_state s;
    memset(&s, 0, sizeof(s));
    br_init(&s);
    s.nlines = 40;
    s.scroll = 0;
    br_scroll_by(&s, -1);
    CHECK(s.scroll == 0);
    br_scroll_by(&s, BR_ROWS + 5);
    CHECK(s.scroll == BR_ROWS + 5);
    br_scroll_by(&s, 999);
    CHECK(s.scroll == 40 - BR_ROWS);
    br_scroll_by(&s, -999);
    CHECK(s.scroll == 0);

    memset(&s, 0, sizeof(s));
    br_init(&s);
    CHECK(br_back(&s) == 0);
    br_hist_push(&s, "http://a/");
    br_hist_push(&s, "http://b/");
    CHECK(s.hist_n == 2);
    br_hist_push(&s, "http://b/"); /* duplicate is not an entry */
    CHECK(s.hist_n == 2);
    CHECK(br_back(&s) == 1);
    CHECK(strcmp(s.url, "http://b/") == 0);
    CHECK(br_back(&s) == 1);
    CHECK(strcmp(s.url, "http://a/") == 0);
    CHECK(br_back(&s) == 0);
    for (int i = 0; i < 10; i++)
    {
        char u[32];
        snprintf(u, sizeof(u), "http://h%d/", i);
        br_hist_push(&s, u);
    }
    CHECK(s.hist_n == BR_HIST);
    CHECK(br_back(&s) == 1);
    CHECK(strcmp(s.url, "http://h9/") == 0);
}

static void test_bounds(void)
{
    br_state s;
    memset(&s, 0, sizeof(s));
    br_text_reset(&s);
    for (int i = 0; i < 20000; i++)
        br_feed(&s, (uint8_t)'x');
    br_finish(&s);
    CHECK(s.text_len == BR_MAX_TEXT);
    CHECK(s.truncated == 1);
    CHECK(s.nlines <= BR_MAX_LINES);

    br_text_reset(&s);
    br_feed(&s, '<');
    for (int i = 0; i < 200; i++)
        br_feed(&s, (uint8_t)'a');
    br_feed(&s, '>');
    br_text_reset(&s);
    br_feed(&s, '&');
    for (int i = 0; i < 200; i++)
        br_feed(&s, (uint8_t)'a');
    br_feed(&s, ';');
    CHECK(s.text_len < BR_MAX_TEXT);
    CHECK(s.nlines <= BR_MAX_LINES);

    br_message(&s, "Error", "the tunnel did not answer");
    CHECK(text_has(s.text, "Error"));
    CHECK(text_has(s.text, "the tunnel did not answer"));
    CHECK(s.nlines > 0);
}

/* The status strip names a connect failure instead of only its stage: the
 * net service already answered with the reason (word 1 of the S_ERR reply),
 * and an unlabeled "stage 2" sent the reader looking in the wrong place. */
static void test_status_reasons(void)
{
    br_state s;
    br_init(&s);
    CHECK(s.err_rc == 0);
    CHECK(strcmp(br_err_reason(0), "") == 0);
    CHECK(strcmp(br_err_reason(1), "no route") == 0);
    CHECK(strcmp(br_err_reason(2), "send failed") == 0);
    CHECK(strcmp(br_err_reason(3), "timeout") == 0);
    CHECK(strcmp(br_err_reason(4), "refused") == 0);
    CHECK(strcmp(br_err_reason(9), "") == 0);
}

int main(void)
{
    test_urls();
    test_search();
    test_document_replace();
    test_entities();
    test_tags();
    test_wrap();
    test_scroll_back();
    test_bounds();
    test_status_reasons();
    if (failures)
    {
        printf("%d browser test(s) failed\n", failures);
        return 1;
    }
    printf("test_browser: all checks passed\n");
    return 0;
}
