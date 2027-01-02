package io.github.fsgzmax.lightchat;

import java.util.Random;

/**
 * Верно ли считает калькулятор. Из корня проекта:
 *   javac -d tests/out app/java/io/github/fsgzmax/lightchat/Calc.java tests/Sums.java && java -cp tests/out io.github.fsgzmax.lightchat.Sums
 */
final class Sums {
    private static int bad;

    private static String count(String s) { try { return Calc.count(s); } catch (Calc.Wrong e) { return "!" + e.getMessage(); } }

    private static void is(String s, String want) {
        String got = count(s);
        if (got.equals(want) || want.equals("!") && got.startsWith("!")) return;
        bad++;
        System.out.println("НЕ ТО: " + s + " -> " + got + ", а нужно " + want);
    }

    /** add - что телефон припишет к вопросу; null - всё равно, лишь бы быстро */
    private static void solved(String s, String add) {
        String got = Calc.solved(s);
        if (add == null || got.equals(add)) return;
        bad++;
        System.out.println("НЕ ТО: " + s + " -> " + got.trim());
    }

    public static void main(String[] a) {
        is("17*23", "= 391"); is("17 × 23 =", "= 391"); is("17 x 23", "= 391"); is("17х23", "= 391"); is("4817*396+1285*47", "= 1967927"); is("2+2*2", "= 6"); is("(2+2)*2", "= 8"); is("2(3+4)", "= 14");
        is("0.1+0.2", "= 0.3"); is("3,5*2", "= 7"); is("19,99 + 0,01", "= 20"); is("1 200 + 350", "= 1550"); is("1 234 567 - 7", "= 1234560"); is("1\u00a0000\u00a0000/4", "= 250000"); is("100.50", "= 100.5"); is("5.", "= 5"); is(".5*4", "= 2");
        is("10/4", "= 2.5"); is("10:4", "= 2.5"); is("45:15", "= 3"); is("100:25", "= 4"); is("9:15 - 0:40", "!"); is("20:10", "!"); is("10 ÷ 4", "= 2.5"); is("1/3", "≈ 0.3333333333"); is("2/3", "≈ 0.6666666667"); is("1/3*3", "≈ 1"); is("1/8", "= 0.125"); is("1234567.891/7", "≈ 176366.8416"); is("10000000000/3", "≈ 3333333333.33"); is("1/7000000000000", "≈ 0.0000000000001428571429");
        is("2400*15%", "= 360"); is("15% * 2400", "= 360"); is("5000-10%", "= 4500"); is("5000 + 20%", "= 6000"); is("100+50*10%", "= 105"); is("17 % 5", "= 2"); is("-7 % 3", "= 2"); is("10%", "= 0.1"); is("(5%+5%)*100", "= 5.25"); is("200*(1+5%)", "= 210");
        is("2^10", "= 1024"); is("2**10", "= 1024"); is("2^3^2", "= 512"); is("-2^2", "= -4"); is("(-2)^2", "= 4"); is("2^-2", "= 0.25"); is("5²+12²", "= 169"); is("2^0.5", "≈ 1.414213562"); is("2^100", "= 1267650600228229401496703205376"); is("1.07^10", "≈ 1.967151357");
        is("100000*(1+0.12/12)^12", "≈ 112682.503"); is("2^3%", "≈ 1.021012126");
        is("sqrt(144)", "= 12"); is("√16 + 1", "= 5"); is("sqrt(2)", "≈ 1.414213562"); is("sqrt 81", "= 9"); is("abs(-5)", "= 5"); is("round(2.5)", "= 3"); is("round(10/3, 2)", "= 3.33"); is("min(3,5)", "= 3"); is("max(1, 2, 3.5)", "= 3.5"); is("sum(1500, 2300, 1200)", "= 5000"); is("sum(1;2;3)", "= 6");
        is("2*pi*3", "≈ 18.84955592"); is("π", "≈ 3.141592654"); is("2pi", "≈ 6.283185307"); is("--5", "= 5"); is("3 - -2", "= 5"); is("5 − 3", "= 2"); is("0*5", "= 0"); is("5-5.0", "= 0"); is("1e3", "!");
        is("gcd(48, 180)", "= 12"); is("GCD(48;180)", "= 12"); is("lcm(4, 6, 10)", "= 60"); is("gcd(0,0)", "= 0"); is("lcm(0,5)", "= 0"); is("log2(1024)", "= 10"); is("log10(1000)", "= 3"); is("ln(10)", "≈ 2.302585093"); is("10!", "= 3628800"); is("5!/3!", "= 20"); is("2^3!", "= 64"); is("20!*50%", "= 1216451004088320000");
        for (String s : new String[] { "gcd(1.5, 3)", "ln(0)", "log2(-1)", "(-1)!", "2.5!", "1001!", "log(100)", "9!!!", "x^2 - 5*x + 6 = 0", "[1, 2]", "", "  ", "=", "1/0", "5 % 0", "0^-1", "1,200*2", "1,234,567", "2+", "*3", "(2+3", "2+3)", "abc", "sin(30)", "2 3", "1.2.3", "sqrt(-1)", "(-8)^0.5", "5 руб", "9^9^9^9", "10^10^10", "min()", "round(1,2,3)", "a=5", "max", "1,,2" }) is(s, "!");
        is("(".repeat(5000), "!"); is("-".repeat(1500) + "1", "!"); is("(".repeat(900) + "1" + ")".repeat(900), "!"); is("9".repeat(1900) + "*" + "9".repeat(50), "≈ 1 * 10^1950");
        String c = "\n\nКалькулятор телефона: ";
        solved("Сколько будет 4817*396+1285*47?", c + "4817*396+1285*47 = 1967927"); solved("Сложи 2 + 3, а потом (4+5)*6.", c + "2 + 3 = 5; (4+5)*6 = 54"); solved("1 200 × 3 рубля", c + "1 200 × 3 = 3600"); solved("x = 5+5", c + "5+5 = 10"); solved("Почём 2*3 рубля", c + "2*3 = 6"); solved("(2+3)*4", c + "(2+3)*4 = 20"); solved("-5+3*2", c + "-5+3*2 = 1"); solved("100 + 15%?", c + "100 + 15% = 115");
        for (String s : new String[] { "", "Привет!", "Позвони 8-900-123-45-67", "с 12-14 мая 2025", "в сезоне 2024/2025", "работает 24/7", "C++ и 5", "версия 1.2.3 + 4.5.6", "в 1969 году", "1+", "+7 900 123 45 67", "a[1]*b", "a1+2*3", "x/2*3", "x / 2*3", "2*3x = 12", "(a)+2*3", "в 9:15 + 5", "5*0/0*(", "цена 1,200*3" }) solved(s, "");
        long t = System.nanoTime();
        solved("1+1 ".repeat(50_000), null); solved("(".repeat(100_000), null); solved("1 ".repeat(100_000), null);
        for (String s : new String[] { "9^99999", "(9^9999)^9999", "1.0000001^99999", "0.5^99999", "9^3000*9^3000", "(1/3)^90000", "2^9999-1", "1000!^90000", "1000!*1000!", "lcm(9^900,7^900,5^900)" }) count(s);
        long ms = (System.nanoTime() - t) / 1_000_000;
        if (ms > 2000) { bad++; System.out.println("Долго: " + ms + " мс"); }
        Random r = new Random(1); // сверка со счётом самой Java
        for (int i = 0; i < 200_000; i++) {
            long x = r.nextInt(100_000), y = r.nextInt(100_000), z = 1 + r.nextInt(999);
            long want = switch (i % 4) { case 0 -> x + y * z; case 1 -> (x - y) * z; case 2 -> x * y - z; default -> -x + y % z; };
            String s = switch (i % 4) { case 0 -> x + "+" + y + "*" + z; case 1 -> "(" + x + "-" + y + ")*" + z; case 2 -> x + " * " + y + " - " + z; default -> "-" + x + " + " + y + " % " + z; };
            if (!count(s).equals("= " + want)) { bad++; System.out.println("НЕ ТО: " + s + " -> " + count(s) + ", а нужно " + want); if (bad > 20) break; }
        }
        String junk = "0123456789.,+-*/^%()! xsqrtminpilog2cd"; // на любую бессмыслицу - число или объяснение, но не сбой
        for (int i = 0; i < 300_000; i++) {
            StringBuilder b = new StringBuilder();
            for (int n = r.nextInt(14); n >= 0; n--) b.append(junk.charAt(r.nextInt(junk.length())));
            try { Calc.count(b.toString()); } catch (Calc.Wrong e) { } catch (RuntimeException | StackOverflowError e) { bad++; System.out.println("СБОЙ: " + b + " -> " + e); if (bad > 20) break; }
        }
        System.out.println(bad == 0 ? "калькулятор: всё верно" : "калькулятор: ошибок " + bad);
        System.exit(bad == 0 ? 0 : 1);
    }
}
