package io.github.fsgzmax.lightchat;

import java.math.BigDecimal;
import java.math.BigInteger;
import java.math.MathContext;
import java.math.RoundingMode;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Калькулятор: в уме модели ошибаются, поэтому пишут выражение, а считает телефон */
final class Calc {
    /** Не посчитать: объяснение прочтёт модель и исправит выражение */
    static final class Wrong extends Exception { Wrong(String why) { super(why); } }

    private static final MathContext EXACT = new MathContext(40);
    private static final int LONGEST = 2000, DEEPEST = 60, DIGITS = 400; // сколько букв в выражении, скобок друг в друге, цифр в числе: иначе телефон считал бы вечно
    private static final BigDecimal PERCENT = new BigDecimal("0.01");
    private static final String KNOWS = "Можно только числа и + - * / ^ % ! ( ), sqrt, abs, round, min, max, sum, gcd, lcm, ln, log2, log10, pi. Остальное реши без калькулятора";

    private final String s;
    private int at, deep;
    private boolean share; // последнее число было с процентом: 5000 - 10% - это 4500

    private Calc(String s) { this.s = s; }

    /** «= 391» или, если пришлось округлить, «≈ 0.3333333333» */
    static String count(String what) throws Wrong {
        if (what.length() > LONGEST) throw new Wrong("Выражение слишком длинное, посчитай по частям");
        Matcher time = TIME.matcher(what);
        if (time.find()) throw new Wrong("Непонятно, время это или деление: " + time.group() + ". Время калькулятор не считает, а для деления пиши /");
        String s = what.toLowerCase(Locale.ROOT).replaceAll("[×·⋅∙]|(?<=[\\d)\\s])[xх](?=[\\d(\\s])", "*").replaceAll("[÷:]", "/").replaceAll("[−–—]", "-").replace("**", "^").replace("²", "^2").replace("³", "^3").replace("√", "sqrt ").replace("π", "pi")
                .replaceAll("[\\u00a0\\u202f\\u2009]", " ").replaceAll("(?<=\\d)[ '_](?=\\d{3}(?!\\d))", "").replaceAll("[\\s=?]+$", "");
        Calc c = new Calc(s);
        if (!s.contains("pi") && s.chars().noneMatch(x -> x >= '0' && x <= '9')) throw new Wrong("Чисел здесь нет, считать нечего. Ответь без калькулятора");
        BigDecimal v = c.sum();
        if (c.peek() != 0) throw c.odd();
        return show(v);
    }

    private static final Pattern TIME = Pattern.compile("(?<![\\d.,])([01]?\\d|2[0-3]):[0-5]\\d(?![\\d.,])");
    private static final Pattern FORMULA = Pattern.compile("(?<![\\p{L}\\d:.,_])(?<![*/+^×÷·)\\]-]\\s{0,2})[-(√]{0,9}\\d[\\d\\s\\u00a0\\u202f.,()+*/^%×·÷−²³√-]{0,300}+"), // похожее на выражение место в вопросе
            WORTHY = Pattern.compile("[\\d)%²³]\\s{0,3}(\\*\\*?|[+^×·÷])\\s{0,3}[-(√]{0,9}\\d"); // одни чёрточки - это даты и телефоны, а не вычитание

    /** Что приписать к вопросу, в котором есть выражения: телефон их уже решил. Для модели, которой в обычном разговоре калькулятор не дан */
    static String solved(String question) {
        StringBuilder b = new StringBuilder();
        Matcher m = FORMULA.matcher(question);
        for (int n = 0; n < 5 && m.find(); ) {
            String one = m.group().replaceAll("[\\s\\u00a0\\u202f.,+*/^×·÷−-]+$", "");
            boolean cut = m.end() < question.length() && Character.isLetter(question.charAt(m.end())) && !Character.isWhitespace(question.charAt(m.end() - 1)); // 2*3x - часть чужого выражения
            if (cut || !WORTHY.matcher(one).find()) continue;
            try {
                String got = count(one);
                b.append(n++ == 0 ? "\n\nКалькулятор телефона: " : "; ").append(one).append(' ').append(got);
            } catch (Wrong e) { /* это не выражение */ }
        }
        return b.toString();
    }

    /** Конечную дробь показываем целиком, бесконечную - десятью цифрами */
    private static String show(BigDecimal v) {
        if (v.signum() == 0) return "= 0";
        BigDecimal r = v.stripTrailingZeros();
        int whole = r.precision() - r.scale(); // цифр до точки
        boolean exact = r.scale() <= 10 && whole <= 40;
        if (!exact) r = r.round(new MathContext(whole > 40 ? 15 : Math.max(whole + 2, 10))).stripTrailingZeros();
        String t = whole > 40 || whole < -20 ? r.toString().replaceAll("E\\+?", " * 10^") : r.toPlainString();
        return (exact ? "= " : "≈ ") + t;
    }

    private BigDecimal sum() throws Wrong {
        if (++deep > DEEPEST) throw new Wrong("Слишком много скобок, посчитай по частям");
        BigDecimal v = product();
        for (char c; (c = peek()) == '+' || c == '-'; ) {
            at++;
            share = false;
            BigDecimal b = product();
            if (share) b = b.multiply(v, EXACT);
            v = fit(c == '+' ? v.add(b) : v.subtract(b));
            share = false;
        }
        deep--;
        return v;
    }

    private BigDecimal product() throws Wrong {
        BigDecimal v = sign();
        while (true) {
            char c = peek();
            if (c == '*' || c == '/' || c == '%') at++; else if (c != '(' && !Character.isLetter(c)) return v; // 2(3 + 4) - тоже умножение
            BigDecimal b = sign();
            share = false;
            if ((c == '/' || c == '%') && b.signum() == 0) throw new Wrong("На ноль делить нельзя");
            v = fit(c == '/' ? v.divide(b, EXACT) : c == '%' ? v.subtract(v.divide(b, EXACT).setScale(0, RoundingMode.FLOOR).multiply(b)) : v.multiply(b));
        }
    }

    private BigDecimal sign() throws Wrong {
        char c = peek();
        if (c != '-' && c != '+') return power();
        at++;
        if (++deep > DEEPEST) throw odd();
        BigDecimal v = sign();
        deep--;
        return c == '-' ? v.negate() : v;
    }

    private BigDecimal power() throws Wrong {
        BigDecimal v = atom();
        for (; peek() == '!'; at++) v = factorial(v);
        v = percent(v);
        if (peek() != '^') return v;
        at++;
        if (++deep > DEEPEST) throw odd();
        BigDecimal n = sign(); // 2^3^2 считается справа налево
        deep--;
        share = false;
        return percent(raise(v, n));
    }

    /** Знак % после числа - проценты, а между числами - остаток от деления */
    private BigDecimal percent(BigDecimal v) {
        share = false;
        if (peek() != '%') return v;
        int i = at + 1;
        while (i < s.length() && s.charAt(i) == ' ') i++;
        if (i < s.length() && (Character.isLetterOrDigit(s.charAt(i)) || s.charAt(i) == '(' || s.charAt(i) == '.')) return v;
        at++;
        share = true;
        return v.multiply(PERCENT);
    }

    private BigDecimal atom() throws Wrong {
        char c = peek();
        if (c == '(') {
            at++;
            BigDecimal v = sum();
            close();
            return v;
        }
        int from = at;
        if (Character.isLetter(c)) {
            while (at < s.length() && Character.isLetterOrDigit(s.charAt(at))) at++;
            return named(s.substring(from, at));
        }
        while (at < s.length() && (digit(at) || s.charAt(at) == '.' || s.charAt(at) == ',' && !listed() && digit(at + 1))) at++;
        String n = s.substring(from, at);
        if (n.matches("\\d{1,3}(,\\d{3})+(\\.\\d+)?|0*[1-9]\\d{0,2},\\d{3}")) throw new Wrong("Непонятно, дробь это или тысячи: " + n + ". Дробную часть пиши через точку, а тысячи не отделяй");
        n = n.replace(',', '.');
        if (!n.matches("\\d+\\.?\\d*|\\.\\d+")) throw odd();
        return fit(new BigDecimal(n.endsWith(".") ? n + "0" : n));
    }

    /** Мы внутри скобок min, max, sum или round: там запятая разделяет числа */
    private int lists;
    private boolean listed() { return lists > 0; }

    private BigDecimal named(String f) throws Wrong {
        if (f.equals("pi")) return new BigDecimal("3.141592653589793238462643383279502884197");
        boolean many = f.equals("min") || f.equals("max") || f.equals("sum") || f.equals("round") || f.equals("gcd") || f.equals("lcm"), log = f.equals("ln") || f.equals("log2") || f.equals("log10");
        if (!many && !log && !f.equals("sqrt") && !f.equals("abs") || peek() != '(' && !f.equals("sqrt")) throw new Wrong("Непонятно: " + f + ". " + KNOWS);
        if (peek() != '(') return root(atom()); // √16
        at++;
        int was = lists;
        lists = many ? was + 1 : 0;
        List<BigDecimal> v = new ArrayList<>();
        v.add(sum());
        while (many && (peek() == ',' || peek() == ';')) { at++; v.add(sum()); }
        lists = was;
        close();
        share = false;
        BigDecimal r = v.get(0);
        if (f.equals("sqrt")) return root(r);
        if (f.equals("abs")) return r.abs();
        if (log) return log(f, r);
        if (f.equals("round")) {
            if (v.size() > 2 || v.size() == 2 && v.get(1).abs().intValue() > 30) throw odd();
            return r.setScale(v.size() == 2 ? v.get(1).intValue() : 0, RoundingMode.HALF_UP);
        }
        for (BigDecimal x : v.subList(1, v.size())) r = f.equals("min") ? r.min(x) : f.equals("max") ? r.max(x) : f.equals("sum") ? r.add(x) : common(r, x, f.equals("gcd"));
        return fit(r);
    }

    /** Наибольший общий делитель или наименьшее общее кратное */
    private static BigDecimal common(BigDecimal a, BigDecimal b, boolean gcd) throws Wrong {
        try {
            BigInteger x = a.toBigIntegerExact(), y = b.toBigIntegerExact(), d = x.gcd(y);
            return new BigDecimal(gcd ? d : d.signum() == 0 ? d : x.multiply(y).abs().divide(d));
        } catch (ArithmeticException e) { throw new Wrong("Общий делитель и общее кратное бывают только у целых чисел"); }
    }

    private static BigDecimal log(String f, BigDecimal v) throws Wrong {
        if (v.signum() <= 0) throw new Wrong("Логарифм бывает только у положительного числа");
        double x = v.doubleValue();
        if (x == 0 || Double.isInfinite(x)) throw huge();
        return new BigDecimal(f.equals("ln") ? Math.log(x) : f.equals("log10") ? Math.log10(x) : Math.log(x) / Math.log(2), new MathContext(14));
    }

    private static BigDecimal factorial(BigDecimal v) throws Wrong {
        if (v.signum() < 0 || v.stripTrailingZeros().scale() > 0 || v.compareTo(BigDecimal.valueOf(1000)) > 0) throw new Wrong("Факториал считается только у целых чисел от 0 до 1000");
        BigInteger r = BigInteger.ONE;
        for (int i = 2; i <= v.intValue(); i++) r = r.multiply(BigInteger.valueOf(i));
        return fit(new BigDecimal(r));
    }

    private static BigDecimal root(BigDecimal v) throws Wrong {
        if (v.signum() < 0) throw new Wrong("Корень из отрицательного числа не извлекается");
        return v.sqrt(EXACT);
    }

    private static BigDecimal raise(BigDecimal v, BigDecimal n) throws Wrong {
        if (v.signum() == 0 && n.signum() < 0) throw new Wrong("На ноль делить нельзя");
        boolean whole = n.stripTrailingZeros().scale() <= 0;
        if (whole && n.abs().compareTo(BigDecimal.valueOf(100_000)) <= 0) {
            int k = n.intValue();
            if ((double) v.precision() * Math.abs(k) <= DIGITS) return k >= 0 ? v.pow(k) : BigDecimal.ONE.divide(v.pow(-k), EXACT);
            return fit(k >= 0 ? v.pow(k, EXACT) : BigDecimal.ONE.divide(v.pow(-k, EXACT), EXACT));
        }
        double r = Math.pow(v.doubleValue(), n.doubleValue());
        if (Double.isNaN(r)) throw new Wrong("Дробная степень отрицательного числа не считается");
        if (Double.isInfinite(r)) throw huge();
        return new BigDecimal(r, new MathContext(14));
    }

    /** Не дать числу разрастись: лишние цифры никому не нужны */
    private static BigDecimal fit(BigDecimal v) throws Wrong {
        if (v.precision() - (long) v.scale() > 3000 || v.scale() > 3000) throw huge();
        return v.precision() > DIGITS ? v.round(EXACT) : v;
    }

    private static Wrong huge() { return new Wrong("Число слишком большое или слишком маленькое"); }

    private void close() throws Wrong {
        if (peek() != ')') throw peek() == 0 ? new Wrong("Не хватает закрывающей скобки") : odd();
        at++;
    }

    private Wrong odd() { return new Wrong((peek() == 0 ? "Выражение не закончено" : "Непонятно: " + s.substring(at, Math.min(s.length(), at + 20))) + ". " + KNOWS); }

    private boolean digit(int i) { return i < s.length() && s.charAt(i) >= '0' && s.charAt(i) <= '9'; }

    /** Следующий знак, 0 - выражение кончилось */
    private char peek() {
        while (at < s.length() && s.charAt(at) == ' ') at++;
        return at < s.length() ? s.charAt(at) : 0;
    }
}
