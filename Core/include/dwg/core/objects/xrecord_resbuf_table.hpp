#pragma once

namespace dwg::core::objects {

inline bool TryClassifyResbuf(int code, int& val_bytes, bool& is_string) {
    val_bytes = 0;
    is_string = false;
    if (code < 0 || code >= 2000) return false;
    if (code >= 300) {
        if (code >= 440) {
            if (code >= 1000) {
                if (code == 1004) val_bytes = -1;
                else if (code <= 1009) is_string = true;
                else if (code <= 1039) val_bytes = 24;
                else if (code <= 1042) val_bytes = 8;
                else if (code <= 1069) val_bytes = 24;
                else if (code == 1070) val_bytes = 2;
                else if (code == 1071) val_bytes = 4;
                else return false;
            } else if (code <= 459) val_bytes = 4;
            else if (code <= 469) val_bytes = 8;
            else if (code <= 479) is_string = true;
            else if (code == 999) is_string = true;
            else return false;
        } else if (code <= 309) is_string = true;
        else if (code <= 319) val_bytes = -1;
        else if (code <= 329) val_bytes = 8;
        else if (code <= 369) val_bytes = 8;
        else if (code <= 389) val_bytes = 2;
        else if (code <= 399) val_bytes = 8;
        else if (code <= 409) val_bytes = 2;
        else if (code <= 419) is_string = true;
        else if (code <= 429) val_bytes = 4;
        else is_string = true;
    } else if (code >= 105) {
        if (code >= 210) {
            if (code <= 269) val_bytes = 24;
            else if (code <= 279) val_bytes = 2;
            else val_bytes = 1;
        } else if (code == 105) val_bytes = 8;
        else if (code <= 109) return false;
        else if (code <= 139) val_bytes = 24;
        else if (code <= 149) val_bytes = 8;
        else if (code <= 169) val_bytes = 8;
        else if (code <= 179) val_bytes = 2;
        else return false;
    } else if (code >= 38) {
        if (code <= 59) val_bytes = 8;
        else if (code <= 79) val_bytes = 2;
        else if (code <= 99) val_bytes = 4;
        else is_string = true;
    } else if (code <= 4) is_string = true;
    else if (code == 5) val_bytes = 8;
    else if (code <= 9) is_string = true;
    else val_bytes = 24;
    return true;
}

inline bool IsResbufRealCode(int code) {
    return (code >= 38 && code <= 59) || (code >= 140 && code <= 149) ||
           (code >= 460 && code <= 469) || (code >= 1040 && code <= 1042);
}

inline bool IsResbufHandleCode(int code) {
    return code == 5 || code == 105 || (code >= 320 && code <= 329) ||
           (code >= 330 && code <= 369) || (code >= 390 && code <= 399);
}

}
