package dev.routerbox.s3;

import java.util.*;

/** A missing binding follows the dashboard. Refresh each distinct saved origin only once. */
final class WidgetTargets {
    // Speed samples are private. Never fall back to a different dashboard selection.
    static String speed(String pinned, Set<String> saved) {
        return pinned != null && pinned.startsWith("https://") && saved.contains(pinned) ? pinned : null;
    }

    static Map<String,List<Integer>> group(Map<Integer,String> widgets, Set<String> saved, String selected) {
        Map<String,List<Integer>> groups = new LinkedHashMap<>();
        for (Map.Entry<Integer,String> entry : widgets.entrySet()) {
            String target = entry.getValue();
            if (target == null || !saved.contains(target)) target = selected;
            groups.computeIfAbsent(target,key -> new ArrayList<>()).add(entry.getKey());
        }
        return groups;
    }
}
