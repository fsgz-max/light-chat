package io.github.fsgzmax.lightchat;

import android.graphics.Typeface;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.BackgroundColorSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.LeadingMarginSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.text.style.URLSpan;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Разметка ответа -> строки списка. Каждый абзац, пункт или кусок кода - отдельная строка: пока ответ пишется, меняется только последняя */
final class Markdown {
    private static final Pattern HEAD = Pattern.compile("^ {0,3}(#{1,6})\\s+(.*?)\\s*#*$");
    private static final Pattern ITEM = Pattern.compile("^(\\s*)([-*+•]|\\d{1,3}[.)])\\s+(.*)$");
    private static final Pattern RULE = Pattern.compile("^ {0,3}([-*_])( *\\1){2,} *$");
    private static final Pattern TABLE = Pattern.compile("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$");
    private static final Pattern FENCE = Pattern.compile("^\\s*(```+|~~~+)\\s*([\\w+#.-]*).*$");

    private final Look look;
    private final List<Row> out = new ArrayList<>();
    private final StringBuilder para = new StringBuilder();
    private int kind = Row.TEXT, level;   // что сейчас копится в para: абзац, пункт списка или цитата
    private String mark = "";
    private final boolean live;           // ответ ещё пишется
    private boolean tail;                 // разбирается самый конец такого ответа

    private Markdown(Look look, boolean live) { this.look = look; this.live = live; }

    static List<Row> rows(String text, Look look, boolean live) {
        Markdown m = new Markdown(look, live);
        m.parse(text.split("\n", -1));
        return m.out;
    }

    private void parse(String[] lines) {
        for (int i = 0; i < lines.length; i++) {
            String s = lines[i], t = s.trim();
            Matcher m = FENCE.matcher(s);
            if (m.matches()) {
                flush();
                StringBuilder code = new StringBuilder();
                String end = m.group(1);
                for (i++; i < lines.length && !lines[i].trim().startsWith(end); i++) code.append(code.length() == 0 ? "" : "\n").append(lines[i]);
                if (i >= lines.length && code.length() > 0 && code.charAt(code.length() - 1) == '\n') code.setLength(code.length() - 1); // код ещё пишется
                out.add(new Row(Row.CODE, code.toString(), m.group(2)));
                continue;
            }
            if (t.equals("$$") || t.equals("\\[") || t.startsWith("\\[") || t.startsWith("$$")) { // формула отдельной строкой
                flush();
                String close = t.startsWith("$$") ? "$$" : "\\]";
                StringBuilder f = new StringBuilder(t.substring(2));
                while (f.indexOf(close) < 0 && i + 1 < lines.length) f.append(' ').append(lines[++i].trim());
                int e = f.indexOf(close);
                String rest = e < 0 ? "" : f.substring(e + 2).trim(); // что написано после формулы в той же строке
                int n = 0;
                while (n < rest.length() && ".,;:!?".indexOf(rest.charAt(n)) >= 0) n++; // знаки препинания остаются при формуле
                out.add(new Row(Row.FORMULA, Formula.plain(e < 0 ? f.toString() : f.substring(0, e)) + rest.substring(0, n), ""));
                rest = rest.substring(n).trim();
                if (rest.startsWith("$$") || rest.startsWith("\\[")) lines[i--] = rest; // ещё одна формула
                else if (!rest.isEmpty()) add(rest);
                continue;
            }
            if (t.isEmpty()) { flush(); continue; }
            if ((m = HEAD.matcher(s)).matches()) {
                flush();
                Row r = new Row(Row.HEAD, inline(m.group(2)), m.group(2));
                r.level = m.group(1).length();
                out.add(r);
                continue;
            }
            if (RULE.matcher(s).matches()) { flush(); out.add(new Row(Row.RULE, "", "")); continue; }
            if (s.indexOf('|') >= 0 && i + 1 < lines.length && lines[i + 1].indexOf('|') >= 0 && TABLE.matcher(lines[i + 1]).matches()) {
                flush();
                StringBuilder raw = new StringBuilder(s);
                List<CharSequence[]> cells = new ArrayList<>();
                cells.add(cells(s));
                for (i += 2; i < lines.length && lines[i].indexOf('|') >= 0; i++) { cells.add(cells(lines[i])); raw.append('\n').append(lines[i]); }
                i--;
                Row r = new Row(Row.TABLE, "", raw.toString());
                r.cells = cells;
                out.add(r);
                continue;
            }
            if ((m = ITEM.matcher(s)).matches()) {
                flush();
                kind = Row.ITEM;
                level = Math.min(4, m.group(1).replace("\t", "    ").length() / 2);
                mark = Character.isDigit(m.group(2).charAt(0)) ? m.group(2) : level % 2 == 0 ? "•" : "◦";
                para.append(m.group(3));
                continue;
            }
            if (t.startsWith(">")) {
                if (kind != Row.QUOTE) { flush(); kind = Row.QUOTE; }
                add(t.substring(1).trim());
                continue;
            }
            if (kind == Row.QUOTE) flush();
            add(t);
        }
        tail = live;
        flush();
    }

    private void add(String t) { para.append(para.length() == 0 ? "" : "\n").append(t); }

    private void flush() {
        if (para.length() > 0) {
            String raw = para.toString();
            SpannableStringBuilder s = inline(raw);
            if (kind == Row.ITEM) {
                s.insert(0, mark + "\t");
                int step = look.dp(20), left = level * step;
                s.setSpan(new LeadingMarginSpan.Standard(left, left + step), 0, s.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
                s.setSpan(new android.text.style.TabStopSpan.Standard(left + step), 0, s.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
                s.setSpan(new ForegroundColorSpan(look.dim), 0, mark.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                raw = level + mark + raw;
            }
            out.add(new Row(kind, s, raw));
        }
        para.setLength(0);
        kind = Row.TEXT;
        level = 0;
        mark = "";
    }

    private CharSequence[] cells(String line) {
        String t = line.trim();
        if (t.startsWith("|")) t = t.substring(1);
        if (t.endsWith("|")) t = t.substring(0, t.length() - 1);
        String[] p = t.split("\\|", -1);
        CharSequence[] c = new CharSequence[p.length];
        for (int i = 0; i < p.length; i++) c[i] = inline(p[i].trim());
        return c;
    }

    // ---- внутри абзаца: **жирный**, *курсив*, `код`, ссылки, формулы ----

    private SpannableStringBuilder inline(String s) {
        SpannableStringBuilder b = new SpannableStringBuilder();
        inline(s, b);
        return b;
    }

    private void inline(String s, SpannableStringBuilder b) {
        for (int i = 0; i < s.length(); ) {
            char c = s.charAt(i);
            int e;
            if (c == '\\' && i + 1 < s.length()) {
                char d = s.charAt(i + 1);
                if (d == '(' && (e = s.indexOf("\\)", i + 2)) > 0) { b.append(Formula.plain(s.substring(i + 2, e))); i = e + 2; continue; }
                if ("\\`*_{}[]()#+-.!|~>$".indexOf(d) >= 0) { b.append(d); i += 2; continue; }
            }
            if (c == '`') {
                int n = 1;
                while (i + n < s.length() && s.charAt(i + n) == '`') n++;
                String q = s.substring(i, i + n);
                if ((e = s.indexOf(q, i + n)) > 0) {
                    int at = b.length();
                    b.append(s.substring(i + n, e).trim());
                    span(b, at, new TypefaceSpan("monospace"), new RelativeSizeSpan(0.92f), new BackgroundColorSpan(look.code));
                    i = e + n;
                    continue;
                }
            }
            if (c == '$' && i + 1 < s.length() && s.charAt(i + 1) > ' ' && (e = s.indexOf('$', i + 1)) > 0 && s.charAt(e - 1) > ' ' && math(s, i + 1, e)) {
                b.append(Formula.plain(s.substring(i + 1, e)));
                i = e + 1;
                continue;
            }
            if ((c == '*' || c == '_' || c == '~') && (e = style(s, i, b)) > 0) { i = e; continue; }
            if (c == '[') {
                int mid = s.indexOf("](", i), end = mid < 0 ? -1 : s.indexOf(')', mid);
                if (end > 0 && s.indexOf('\n', i) < 0 | s.indexOf('\n', i) > end) {
                    int at = b.length();
                    inline(s.substring(i + 1, mid), b);
                    span(b, at, new URLSpan(s.substring(mid + 2, end).split(" ")[0]));
                    i = end + 1;
                    continue;
                }
            }
            b.append(c);
            i++;
        }
    }

    /** Похоже ли на формулу: иначе «от $5 до $10» превратилось бы в неё */
    private static boolean math(String s, int from, int to) {
        if (to + 1 < s.length() && Character.isDigit(s.charAt(to + 1))) return false;
        for (int i = from; i < to; i++) if ("\\^_=+<>".indexOf(s.charAt(i)) >= 0) return true;
        return to - from <= 3;
    }

    /** Выделение с места i: дописывает текст и возвращает, где оно кончилось, или -1 */
    private int style(String s, int i, SpannableStringBuilder b) {
        char c = s.charAt(i);
        int n = 1;
        while (n < 3 && i + n < s.length() && s.charAt(i + n) == c) n++;
        if (c == '~' && n != 2) return -1;
        int from = i + n;
        if (from >= s.length()) return tail && c == '*' ? from : -1; // звёздочка в самом конце: чего ради она, станет ясно со следующим словом
        if (s.charAt(from) <= ' ') return -1;
        if (c == '_' && i > 0 && Character.isLetterOrDigit(s.charAt(i - 1))) return -1; // имя_переменной
        String close = s.substring(i, from);
        for (int e = s.indexOf(close, from); e > 0; e = s.indexOf(close, e + 1)) {
            boolean word = c == '_' && e + n < s.length() && Character.isLetterOrDigit(s.charAt(e + n));
            boolean more = n < 3 && e + n < s.length() && s.charAt(e + n) == c; // это часть более длинного знака
            if (s.charAt(e - 1) <= ' ' || word) continue;
            if (more) { while (e < s.length() && s.charAt(e) == c) e++; continue; }
            int at = b.length();
            inline(s.substring(from, e), b);
            span(b, at, c == '~' ? new StrikethroughSpan() : new StyleSpan(n == 1 ? Typeface.ITALIC : n == 2 ? Typeface.BOLD : Typeface.BOLD_ITALIC));
            return e + n;
        }
        if (tail && c == '*' && n == 2) { // жирный ещё не дописан: показываем его жирным сразу, а не звёздочками
            int at = b.length();
            inline(s.substring(from), b);
            span(b, at, new StyleSpan(Typeface.BOLD));
            return s.length();
        }
        return -1;
    }

    private static void span(SpannableStringBuilder b, int at, Object... what) {
        for (Object o : what) b.setSpan(o, at, b.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }
}
