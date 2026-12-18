package dev.routerbox.s3;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.*;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import java.util.Locale;

abstract class Page extends Activity {
    LinearLayout layout;
    private LinearLayout content;
    ScrollView scroll;
    final boolean russian = Locale.getDefault().getLanguage().equals("ru");
    static final int INK = 0xff101c42, GRAY = 0xff516280, INDIGO = 0xff365bf5, WHITE = 0xffffffff;
    static final int GREEN = 0xff007451, RED = 0xffa93645, TINT = 0xffecf1ff, LINE = 0xffe1e8f5;

    String tr(String ru, String en) { return russian ? ru : en; }
    int dp(int size) { return Math.round(size * getResources().getDisplayMetrics().density); }
    GradientDrawable fill(int color, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radius));
        return d;
    }
    RippleDrawable touch(int color, int radius) {
        return new RippleDrawable(ColorStateList.valueOf(color == INDIGO ? 0x40ffffff : 0x24365bf5),
            fill(color,radius), fill(WHITE,radius));
    }
    <T extends View> T add(T view, int margin) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1,-2);
        p.topMargin = dp(margin);
        layout.addView(view,p);
        return view;
    }
    LinearLayout row(int margin) {
        LinearLayout view = add(new LinearLayout(this),margin);
        view.setGravity(Gravity.CENTER_VERTICAL);
        return view;
    }
    void reset() {
        layout = content;
        content.removeAllViews();
        scroll.scrollTo(0,0);
    }
    void panel(int margin) {
        endPanel();
        layout = add(new LinearLayout(this),margin);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(16),dp(16),dp(16),dp(16));
        GradientDrawable card = fill(WHITE,20);
        card.setStroke(dp(1),LINE);
        layout.setBackground(card);
    }
    void endPanel() { layout = content; }
    TextView label(String text, int size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setIncludeFontPadding(false);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }
    Drawable icon(int resource, int size, int color) {
        Drawable d = getDrawable(resource).mutate();
        d.setBounds(0,0,dp(size),dp(size));
        d.setTint(color);
        return d;
    }
    void title(String text, int resource) {
        TextView t = add(label(text,18,INK,true),0);
        t.setCompoundDrawables(icon(resource,22,INDIGO),null,null,null);
        t.setCompoundDrawablePadding(dp(10));
        t.setGravity(Gravity.CENTER_VERTICAL);
    }
    ImageButton tool(LinearLayout row, int resource, String text, View.OnClickListener action) {
        ImageButton b = new ImageButton(this);
        b.setBackground(touch(WHITE,16));
        b.setImageResource(resource);
        b.setContentDescription(text);
        b.setOnClickListener(action);
        row.addView(b,dp(48),dp(48));
        return b;
    }
    Button button(String text, boolean primary, View.OnClickListener onClick) {
        Button b = new Button(this);
        b.setStateListAnimator(null);
        b.setAllCaps(false);
        b.setText(text);
        b.setTextSize(15);
        b.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        b.setTextColor(primary ? WHITE : 0xff2545c5);
        b.setBackground(touch(primary ? INDIGO : TINT,14));
        b.setMinHeight(dp(50));
        b.setPadding(dp(14),dp(12),dp(14),dp(12));
        b.setOnClickListener(onClick);
        return add(b,12);
    }
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        scroll = new ScrollView(this);
        layout = content = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        int inset = dp(Math.max(16,(getResources().getConfiguration().screenWidthDp - 600) / 2));
        layout.setPadding(inset,dp(12),inset,dp(30));
        scroll.addView(layout);
        setContentView(scroll);
    }

    void toast(String text) { Toast.makeText(this,text,Toast.LENGTH_LONG).show(); }

    EditText field(LinearLayout parent, String hint, boolean secret) {
        EditText v = new EditText(this);
        v.setHint(hint);
        v.setSingleLine();
        v.setSaveEnabled(false);
        v.setBackgroundResource(R.drawable.field);
        v.setTextSize(16);
        v.setTextColor(INK);
        v.setHintTextColor(0xff607090);
        v.setPadding(dp(14),dp(12),dp(14),dp(12));
        v.setMinHeight(dp(50));
        if (secret) {
            v.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
            v.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
            v.setImeOptions(android.view.inputmethod.EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        }
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1,-2);
        p.topMargin = dp(8);
        parent.addView(v,p);
        return v;
    }
}
