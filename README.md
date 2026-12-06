# Fire Protection Engineering Platform — Prototype Repository

[English](#english) | [فارسی](#فارسی)

<a name="english"></a>

> **Safety status:** This checkout is a software prototype, not a production fire-protection design tool. It is not NFPA-compliant certification, AHJ approval, a professional engineering opinion, or a substitute for a qualified engineer/designer. The current standards-labeled rule data and engineering methods have not received independent domain review. Do not use prototype outputs as construction or approval documents.

## Current project status

This repository currently contains a legacy C++ core, .NET backend sources, a Vite/React demo, JSON rule records, and test/readiness scripts. The proposed strict-TypeScript pnpm/NestJS/Next.js platform has **not** been scaffolded. No sourced jurisdiction/adoption or competitor-research package is retained in this checkout. The Phase 0 gate is **NOT PASSED**; applicable standards, rule provenance, and independent review remain outstanding.

The current web page uses hard-coded mock geometry. BCF annotations are local UI state, not verified persistence. WebGPU is disabled. There is no production PDF renderer, verified manufacturer catalog, validated multi-tenant service, or end-to-end AHJ workflow.

## Safety and rule status

- A software test passing means only that the tested code path behaved as asserted; it does not prove the rule is correct or accepted by an AHJ.
- Standards editions and jurisdiction-specific rules must be explicitly selected and sourced. Existing JSON records are unverified fixtures, not an approved rule pack.
- Missing or unverified requirements must never produce a compliance PASS.
- No specialist, PE, NFPA-professor, or independent engineering review is claimed.
- AI optimization N=20, ESFR reference calculations, and WebGPU performance reports are `NOT_RUN`.
- The storage discriminator report verifies only a narrow software regression and does not validate NFPA 13 text or a facility design.
- The end-to-end harness is `INCOMPLETE` (3/8 workflow stages verified).

## Local verification snapshot

Checks run locally for the current tracked changes:

- Python report-integrity suite: 13/13 passed; `compileall` and the native binding consistency check passed.
- Frontend production build passed, and `npm audit` reported zero vulnerabilities. The build emitted a large-chunk warning (about 689 kB minified JavaScript).
- `git diff --check` passed.
- Native C++ CTest was previously recorded as 8/8, but was not rerun here because `cmake` is unavailable in the current shell. Backend/.NET tests and hosted GitHub Actions were not run.

These checks do not provide independent engineering or code-compliance validation. Jurisdiction, standards, and competitor research is not preserved in this checkout; no current code-compliance determination is claimed.

## Legacy demo commands

These commands exercise parts of the existing prototype only; they do not validate standards correctness.

```bash
# Native C++ library and tests
cmake -S core -B /tmp/f2s-core-build -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/f2s-core-build --parallel
ctest --test-dir /tmp/f2s-core-build --output-on-failure

# Python report-integrity tests
python3 -m unittest discover -s scripts/tests -v

# Web demo
cd web
npm ci
npm run build
```

Backend/.NET execution has not been verified in this environment. Do not rely on any endpoint or integration without independent verification.

---

<a name="فارسی"></a>

## فارسی

> **وضعیت ایمنی:** این مخزن یک نمونهٔ نرم‌افزاری است، نه ابزار تولیدی طراحی حفاظت در برابر حریق. این محصول گواهی انطباق با NFPA، تأیید مرجع ذی‌صلاح (AHJ)، نظر مهندسی حرفه‌ای یا جایگزین مهندس/طراح واجد صلاحیت نیست. قواعد و روش‌های مهندسی موجود هنوز بازبینی مستقل تخصصی نشده‌اند. خروجی نمونه را برای اجرا یا تأیید پروژه استفاده نکنید.

### وضعیت فعلی پروژه

مخزن فعلی شامل هستهٔ قدیمی C++، منابع بک‌اند .NET، دموی Vite/React، داده‌های JSON و اسکریپت‌های آزمون/آمادگی است. سکوی پیشنهادی TypeScript با pnpm، NestJS و Next.js هنوز ساخته نشده است. بستهٔ پژوهش و تصمیم‌های فاز صفر در این نسخه نگهداری نمی‌شود؛ دروازهٔ فاز **NOT PASSED** است و مبنای استانداردها، پژوهش حوزهٔ قضایی و بازبینی مستقل همچنان تأیید نشده‌اند.

صفحهٔ وب فعلی از هندسهٔ نمایشی ثابت استفاده می‌کند. یادداشت‌های BCF فقط در وضعیت محلی رابط کاربری هستند و ذخیره‌سازی پایدارشان تأیید نشده است. WebGPU غیرفعال است. رندرر تولیدی PDF، کاتالوگ تأییدشدهٔ سازندگان، سرویس چندمستاجری اعتبارسنجی‌شده یا گردش‌کار کامل AHJ وجود ندارد.

### وضعیت قواعد و ایمنی

- موفقیت آزمون نرم‌افزار فقط رفتار همان مسیر آزموده‌شده را نشان می‌دهد؛ درستی قاعده یا پذیرش آن توسط AHJ را ثابت نمی‌کند.
- ویرایش استاندارد و قواعد حوزهٔ قضایی باید صریحاً انتخاب و مستند شوند. رکوردهای JSON موجود تأییدنشده‌اند و بستهٔ قواعد مصوب محسوب نمی‌شوند.
- ورودی یا الزام مفقود/تأییدنشده نباید نتیجهٔ انطباق `PASS` تولید کند.
- هیچ بازبینی مستقل مهندسی، PE، NFPA یا متخصص ادعا نمی‌شود.
- گزارش‌های بهینه‌سازی AI با N=20، محاسبات مرجع ESFR و کارایی WebGPU وضعیت `NOT_RUN` دارند.
- گزارش تفکیک انبار فقط یک رگرسیون محدود نرم‌افزاری را بررسی می‌کند؛ متن NFPA 13 یا طراحی یک تأسیسات را اعتبارسنجی نمی‌کند.
- گردش‌کار سرتاسری `INCOMPLETE` است و ۳ از ۸ مرحله تأیید شده‌اند.

### خلاصهٔ آزمون‌های محلی

- آزمون‌های صحت گزارش Python: ۱۳ از ۱۳ موفق؛ `compileall` و بررسی همگامی اتصال‌های native موفق.
- ساخت تولیدی فرانت‌اند موفق بود و `npm audit` هیچ آسیب‌پذیری‌ای گزارش نکرد؛ بستهٔ JavaScript بهینه‌شده حدود ۶۸۹ کیلوبایت است و هشدار اندازه دارد.
- `git diff --check` موفق بود.
- اجرای قبلی CTest بومی ۸ از ۸ ثبت شده است؛ در این نوبت به‌دلیل نبود `cmake` اجرا نشد. آزمون‌های بک‌اند/.NET و GitHub Actions میزبانی‌شده اجرا نشده‌اند.

این بررسی‌ها جایگزین اعتبارسنجی مهندسی مستقل یا اثبات انطباق با مقررات نیستند. پژوهش حوزهٔ قضایی، استانداردها و رقبا در این نسخه نگهداری نمی‌شود و هیچ نتیجهٔ انطباق با مقررات ادعا نمی‌شود.
