package io.github.fsgzmax.lightchat;

import java.util.List;
import java.util.Locale;

/** Приложение по названию, как его сказал человек: «ютуб», «телеграм», «калькулятор» */
final class Apps {
    private static final String[] ALIAS = { // как говорят и как написано под значком
            "ютуб youtube", "ютюб youtube", "телеграм telegram", "телега telegram", "телеграмм telegram", "вотсап whatsapp", "ватсап whatsapp", "вацап whatsapp", "инстаграм instagram", "инста instagram",
            "вконтакте vk", "вк vk", "вк вконтакте", "вайлдберриз wildberries", "вайлдберис wildberries", "googleplay playмаркет", "vkontakte vk", "хром chrome", "гугл google", "тикток tiktok", "дискорд discord", "спотифай spotify", "зум zoom", "вайбер viber", "фейсбук facebook", "стим steam", "нетфликс netflix",
            "плеймаркет playstore", "googleplay playstore", "playmarket playstore", "плеймаркет playмаркет", "гуглкарты googlemaps", "яндекскарты yandexmaps", "джимейл gmail", "почта gmail",
            "камера camera", "часы clock", "настройки settings", "калькулятор calculator", "галерея gallery", "галерея photos", "фото photos", "календарь calendar", "карты maps", "файлы files", "контакты contacts",
            "телефон phone", "сообщения messages", "музыка music", "браузер chrome", "браузер internet", "заметки notes" };
    private static final String FROM = "абвгдезийклмнопрстуфхцчшщъыьэюя";
    private static final String[] TO = { "a", "b", "v", "g", "d", "e", "z", "i", "i", "k", "l", "m", "n", "o", "p", "r", "s", "t", "u", "f", "h", "c", "ch", "sh", "sh", "", "y", "", "e", "yu", "ya" };

    /** Номер самого похожего названия или -1 */
    static int find(String want, List<String> names) {
        String w = plain(want);
        int best = -1, most = 0;
        for (int i = 0; i < names.size(); i++) {
            int s = like(w, plain(names.get(i)));
            if (s > most || s == most && best >= 0 && s > 0 && names.get(i).length() < names.get(best).length()) { most = s; best = i; }
        }
        return best;
    }

    private static int like(String a, String b) {
        if (a.isEmpty() || b.isEmpty()) return 0;
        if (a.equals(b)) return 100;
        for (String s : ALIAS) {
            String[] p = s.split(" ");
            if (a.equals(p[0]) && b.equals(p[1]) || a.equals(p[1]) && b.equals(p[0])) return 95;
        }
        String x = latin(a), y = latin(b);
        if (x.equals(y)) return 90;
        int shorter = Math.min(x.length(), y.length());
        if (shorter >= 3 && (x.startsWith(y) || y.startsWith(x))) return 80;
        if (shorter >= 4 && (x.contains(y) || y.contains(x))) return 70;
        int same = 100 - 100 * distance(x, y) / Math.max(x.length(), y.length());
        return shorter >= 4 && same >= 75 ? same - 20 : 0;
    }

    /** Буквы и цифры без пробелов, маленькие и без «ё» */
    private static String plain(String s) {
        StringBuilder b = new StringBuilder();
        for (char c : s.toLowerCase(Locale.ROOT).toCharArray()) if (Character.isLetterOrDigit(c)) b.append(c == 'ё' ? 'е' : c);
        return b.toString();
    }

    private static String latin(String s) {
        StringBuilder b = new StringBuilder();
        for (char c : s.toCharArray()) {
            int i = c == 'ж' ? -1 : FROM.indexOf(c);
            b.append(c == 'ж' ? "zh" : i < 0 ? "" + c : TO[i]);
        }
        return b.toString();
    }

    /** Сколько букв нужно заменить, вставить или убрать */
    private static int distance(String a, String b) {
        int[] row = new int[b.length() + 1];
        for (int j = 0; j < row.length; j++) row[j] = j;
        for (int i = 1; i <= a.length(); i++) {
            int was = row[0];
            row[0] = i;
            for (int j = 1; j < row.length; j++) {
                int up = row[j];
                row[j] = Math.min(Math.min(row[j], row[j - 1]) + 1, was + (a.charAt(i - 1) == b.charAt(j - 1) ? 0 : 1));
                was = up;
            }
        }
        return row[b.length()];
    }

    private Apps() {}
}
