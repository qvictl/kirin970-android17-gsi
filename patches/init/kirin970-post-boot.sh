#!/system/bin/sh

# Initialize default Credential Manager and Autofill providers on GSIs where
# config_primaryCredentialProviderService / config_enabledCredentialProviderService
# are empty, without overwriting any user-configured provider.
GMS_PKG="com.google.android.gms"
GMS_CREDMAN="${GMS_PKG}/com.google.android.gms.auth.api.credentials.credman.service.PasswordAndPasskeyService"
GMS_AUTOFILL="${GMS_PKG}/com.google.android.gms.autofill.service.AutofillService"

if ! pm list packages "$GMS_PKG" 2>/dev/null | grep -qx "package:${GMS_PKG}"; then
    exit 0
fi

changed=0

cur_primary="$(settings get secure credential_service_primary 2>/dev/null)"
if [ -z "$cur_primary" ] || [ "$cur_primary" = "null" ]; then
    settings put secure credential_service_primary "$GMS_CREDMAN"
    changed=1

    cur_cred="$(settings get secure credential_service 2>/dev/null)"
    if [ -z "$cur_cred" ] || [ "$cur_cred" = "null" ]; then
        settings put secure credential_service "$GMS_CREDMAN"
    fi

    cur_autofill="$(settings get secure autofill_service 2>/dev/null)"
    if [ -z "$cur_autofill" ] || [ "$cur_autofill" = "null" ]; then
        settings put secure autofill_service "$GMS_AUTOFILL"
    fi
fi

if [ "$changed" -eq 1 ]; then
    log -t kirin970-post-boot "Initialized default GMS Credential Manager and Autofill providers"
fi
