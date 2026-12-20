package dev.routerbox.s3;

import java.util.Arrays;
import java.util.List;

/** Locations use a resolution-independent grid, with one address per cell. */
final class SitePlan {
    static final int SIDE = 6;
    private final List<String> pins = Arrays.asList(new String[SIDE * SIDE]);

    String at(int cell) { return pins.get(cell); }
    int cell(String address) { return pins.indexOf(address); }
    void remove(String address) {
        int old = cell(address);
        if (old >= 0) pins.set(old,null);
    }

    boolean put(String address, int cell) {
        if (address == null || cell < 0 || cell >= pins.size()) return false;
        if (at(cell) != null && !address.equals(at(cell))) return false;
        remove(address);
        pins.set(cell,address);
        return true;
    }
}
