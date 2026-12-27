package io.github.fsgzmax.lightchat;

import java.util.HashMap;
import java.util.Map;

/** Формулы LaTeX обычными знаками: x^{2} -> x², \frac{a}{b} -> a/b. Для чата этого достаточно, отдельный рисовальщик формул не нужен */
final class Formula {
    private static final Map<String, String> SIGNS = new HashMap<>();
    static {
        String t = "times × cdot · div ÷ pm ± mp ∓ le ≤ leq ≤ ge ≥ geq ≥ ne ≠ neq ≠ approx ≈ equiv ≡ sim ∼ propto ∝ infty ∞ to → rightarrow → Rightarrow ⇒ implies ⇒ "
                + "leftarrow ← Leftarrow ⇐ iff ⇔ Leftrightarrow ⇔ in ∈ notin ∉ subset ⊂ subseteq ⊆ cup ∪ cap ∩ emptyset ∅ forall ∀ exists ∃ neg ¬ land ∧ lor ∨ "
                + "sum ∑ prod ∏ int ∫ partial ∂ nabla ∇ angle ∠ circ ° degree ° perp ⊥ parallel ∥ ldots … dots … cdots ⋯ vdots ⋮ mid | "
                + "alpha α beta β gamma γ delta δ epsilon ε varepsilon ε zeta ζ eta η theta θ iota ι kappa κ lambda λ mu μ nu ν xi ξ pi π rho ρ sigma σ tau τ upsilon υ "
                + "phi φ varphi φ chi χ psi ψ omega ω Gamma Γ Delta Δ Theta Θ Lambda Λ Xi Ξ Pi Π Sigma Σ Phi Φ Psi Ψ Omega Ω "
                + "lfloor ⌊ rfloor ⌋ lceil ⌈ rceil ⌉ langle ⟨ rangle ⟩ hbar ℏ ell ℓ star ⋆ ast ∗ checkmark ✓";
        String[] p = t.split(" ");
        for (int i = 0; i < p.length; i += 2) SIGNS.put(p[i], p[i + 1]);
        for (String s : "sin cos tan cot log ln lg exp lim max min gcd det arcsin arccos arctan mod".split(" ")) SIGNS.put(s, s);
        SIGNS.put("quad", "  "); SIGNS.put("qquad", "    ");
        for (String s : "left right big Big bigg Bigg displaystyle limits".split(" ")) SIGNS.put(s, "");
    }
    private static final String UP = "0⁰1¹2²3³4⁴5⁵6⁶7⁷8⁸9⁹+⁺-⁻−⁻=⁼(⁽)⁾nⁿiⁱxˣyʸaᵃbᵇcᶜdᵈeᵉkᵏmᵐpᵖtᵗTᵀ";
    private static final String DOWN = "0₀1₁2₂3₃4₄5₅6₆7₇8₈9₉+₊-₋=₌(₍)₎aₐeₑiᵢjⱼkₖlₗmₘnₙoₒpₚrᵣsₛtₜuᵤvᵥxₓ";

    private final String s;
    private int i;

    private Formula(String s) { this.s = s; }

    static String plain(String s) { return new Formula(s).run(false).trim(); }

    /** До конца или до закрывающей скобки */
    private String run(boolean inside) {
        StringBuilder out = new StringBuilder();
        while (i < s.length()) {
            char c = s.charAt(i);
            if (c == '}' && inside) { i++; break; }
            if (c == '{') { i++; out.append(run(true)); }
            else if (c == '\\') out.append(command());
            else if (c == '^' || c == '_') { i++; out.append(small(argument(), c == '^')); }
            else if (c == '&') { i++; out.append(' '); }
            else { i++; out.append(c); }
        }
        return out.toString();
    }

    private String argument() {
        while (i < s.length() && s.charAt(i) == ' ') i++;
        if (i >= s.length()) return "";
        if (s.charAt(i) == '{') { i++; return run(true); }
        if (s.charAt(i) == '\\') return command();
        return String.valueOf(s.charAt(i++));
    }

    private String command() {
        int from = ++i;
        while (i < s.length() && Character.isLetter(s.charAt(i))) i++;
        if (i == from) { // знак после черты: \\ - новая строка, \, - пробел, \{ - сама скобка
            if (i >= s.length()) return "";
            char c = s.charAt(i++);
            return c == '\\' ? "\n" : c == ',' || c == ';' || c == ':' || c == ' ' ? " " : c == '!' ? "" : String.valueOf(c);
        }
        String name = s.substring(from, i);
        switch (name) {
            case "frac": case "dfrac": case "tfrac": return group(argument()) + "/" + group(argument());
            case "sqrt": {
                String root = "√";
                if (i < s.length() && s.charAt(i) == '[') { int e = s.indexOf(']', i); if (e > 0) { root = small(s.substring(i + 1, e), true) + "√"; i = e + 1; } }
                return root + group(argument());
            }
            case "text": case "mathrm": case "mathbf": case "mathit": case "textbf": case "mathbb": case "mathcal": case "operatorname": case "boxed":
            case "vec": case "bar": case "hat": case "overline": case "underline": return argument();
            case "begin": case "end": argument(); return "";
            default:
                String sign = SIGNS.get(name);
                return sign != null ? sign : name;
        }
    }

    /** Скобки нужны, только если внутри не одно слово или число */
    private static String group(String a) {
        for (int k = 0; k < a.length(); k++) {
            char c = a.charAt(k);
            if (!Character.isLetterOrDigit(c) && c != '.' && c != ',' && c != '√' && !(c >= '⁰' && c <= '₟')) return "(" + a + ")";
        }
        return a;
    }

    /** Мелкими знаками, если такие есть для каждой буквы; иначе x^(…) */
    private static String small(String a, boolean up) {
        if (a.equals("°")) return a;
        String table = up ? UP : DOWN;
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < a.length(); k++) {
            int at = -1;
            for (int j = 0; j < table.length(); j += 2) if (table.charAt(j) == a.charAt(k)) at = j;
            if (at < 0) return (up ? "^" : "_") + group(a);
            out.append(table.charAt(at + 1));
        }
        return out.toString();
    }
}
