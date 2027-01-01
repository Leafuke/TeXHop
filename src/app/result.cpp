#include "app/result.hpp"
#include <ctime>

namespace texhop {
Msg confirmation_warning(FormatRisk risk) noexcept {
    switch (risk) {
    case FormatRisk::Formatting: return Msg::LossFormatting;
    case FormatRisk::Chat: return Msg::LossChat;
    case FormatRisk::Object: return Msg::LossObject;
    default: return Msg::LossAdditional;
    }
}

std::wstring pending_copy_text(bool skip,std::chrono::system_clock::time_point deadline) {
    const auto time=std::chrono::system_clock::to_time_t(std::chrono::floor<std::chrono::seconds>(deadline));
    std::tm local{};
    if (localtime_s(&local,&time)!=0) return tr(skip?Msg::SkipReady:Msg::OnceReady);
    const auto stamp=std::format(L"{:02}:{:02}:{:02}",local.tm_hour,local.tm_min,local.tm_sec);
    return message_text(skip?Msg::SkipUntil:Msg::OnceUntil,stamp);
}

namespace {
Msg reason(const ConvertReason& error) noexcept {
    switch(error.code) {
    case ConvertCode::AlreadyStructured: return Msg::NativeOnly;
    case ConvertCode::SourceMismatch:
        switch (error.conflict) {
        case Conflict::Sign: return Msg::SignConflict;
        case Conflict::Exponent: return Msg::ExponentConflict;
        case Conflict::Subscript: return Msg::SubConflict;
        default: return Msg::Mismatch;
        }
    case ConvertCode::WpsUnsupported: return Msg::WpsUnsupported;
    case ConvertCode::UnsupportedRich: return Msg::Incomplete;
    case ConvertCode::NoMath: return Msg::NoFormula;
    case ConvertCode::AmbiguousTable: return Msg::Columns;
    case ConvertCode::InvalidInput: return Msg::InvalidCharacters;
    case ConvertCode::UnclosedDelimiter: return Msg::Unclosed;
    case ConvertCode::ForbiddenCommand: return Msg::Forbidden;
    case ConvertCode::InvalidStructure: return Msg::InvalidStructure;
    case ConvertCode::ParseFailed: return Msg::Syntax;
    case ConvertCode::LimitExceeded: return Msg::Limit;
    case ConvertCode::Cancelled: return Msg::Cancelled;
    default: return Msg::EngineError;
    }
}
Msg commit_message(const CommitResult& commit) noexcept {
    switch(commit.state) {
    case CommitState::Restored: return commit.error == ClipboardError::None ? Msg::Restored : Msg::WriteFailed;
    case CommitState::TextOnly: return Msg::TextOnly;
    case CommitState::Unconfirmed: return Msg::Unconfirmed;
    default: break;
    }
    switch (commit.error) {
    case ClipboardError::WpsFailed: return Msg::WpsFailed;
    case ClipboardError::Busy: return Msg::Busy;
    case ClipboardError::Stale: return Msg::Stale;
    case ClipboardError::Cancelled: return Msg::Cancelled;
    case ClipboardError::Expired: return Msg::OnceExpired;
    case ClipboardError::OwnWrite: return Msg::OwnWrite;
    case ClipboardError::AlreadyStructured: return Msg::AlreadyMath;
    case ClipboardError::Protected: return Msg::Protected;
    case ClipboardError::SourceDenied: return Msg::Denied;
    case ClipboardError::Unsupported: return Msg::Unsupported;
    case ClipboardError::MissingText: return Msg::MissingText;
    case ClipboardError::Embedded: return Msg::Embedded;
    case ClipboardError::NeedsConfirmation: return Msg::NeedConsent;
    case ClipboardError::ConfirmationExpired: return Msg::ConfirmExpired;
    case ClipboardError::Declined: return Msg::Cancelled;
    case ClipboardError::ReadTimeout: return Msg::ReadTimeout;
    case ClipboardError::ReaderFailed: return Msg::ReaderFailed;
    case ClipboardError::ServicePaused: return Msg::ServicePaused;
    case ClipboardError::TaskTimeout: return Msg::TaskTimeout;
    case ClipboardError::ConversionTimeout: return Msg::ConversionTimeout;
    case ClipboardError::Superseded: return Msg::Superseded;
    case ClipboardError::NoMath: return Msg::NoDelimiter;
    case ClipboardError::TooLarge: return Msg::TooLarge;
    case ClipboardError::InvalidHtml: case ClipboardError::InvalidText: return Msg::UnsafeFormat;
    case ClipboardError::ReadFailed: return Msg::ReadFailed;
    case ClipboardError::CloseFailed: return Msg::CloseFailed;
    default: return Msg::NotWritten;
    }
}
}
bool RecentConversion::expire(std::uint32_t sequence) noexcept {
    if (!report_ || (sequence && report_->sequence==sequence)) return false;
    report_.reset();
    return true;
}

bool RecentConversion::accept(const Report& report,std::uint64_t current,std::uint32_t sequence) {
    if (!current || current!=report.commit.job_id) return false;
    expire(sequence);
    if (!sequence || sequence!=report.sequence) return false;
    if (report.mode==Mode::Restore && report.commit.state==CommitState::Restored) {
        report_.reset();
        return false;
    }
    if (report.commit.error==ClipboardError::OwnWrite || report.commit.error==ClipboardError::Stale ||
        report.commit.error==ClipboardError::Cancelled ||
        (report.mode==Mode::Restore && report.commit.state==CommitState::Unchanged)) return false;
    report_=report;
    return true;
}

std::wstring problem_text(const ConvertReason& error) {
    const auto label=tr(reason(error));
    return error.formula_number ? message_text(Msg::ProblemAt,*error.formula_number,label) : std::wstring(label);
}

std::wstring conversion_line(const Report& result,bool compact) {
    const auto& counts=result.conversion;
    std::wstring line;
    auto add=[&](std::wstring_view field) {
        if (!line.empty()) line+=L" · ";
        line+=field;
    };
    if (result.formulas) add(quantity(result.formulas,Msg::ConvertedOne,Msg::ConvertedMany));
    else if (!counts.wps_count) add(tr(Msg::Merged));
    if (result.commit.native_published()) {
        add(message_text(Msg::WpsCount,counts.wps_count));
        if (counts.wps_literal) add(message_text(Msg::WpsSource,counts.wps_literal));
    }
    if (counts.preserved && (!compact || !result.formulas))
        add(quantity(counts.preserved,Msg::KeptOne,Msg::KeptMany));
    if (counts.literal) add(quantity(counts.literal,Msg::SourceOne,Msg::SourceMany));
    if (counts.proof==SourceProof::UnicodeOnly) add(tr(Msg::UnicodeUsed));
    else if (counts.path==InputPath::Reflow) add(tr(compact ? Msg::Simplified : Msg::Reflow));
    else if (!compact && counts.path==InputPath::Rich) add(tr(Msg::Rich));
    else if (!compact && !counts.preserved && !counts.literal) add(tr(Msg::Paste));
    return line;
}
std::wstring describe(const Report& result) {
    if (result.commit.error==ClipboardError::NeedsConfirmation) {
        constexpr Msg risks[]{Msg::NeedConsent,Msg::KeepStyles,Msg::KeepChat,Msg::KeepAdditional,Msg::KeepObject};
        const auto why=tr(result.conversion.proof==SourceProof::UnicodeOnly ?
            Msg::UnicodeSkipped : risks[std::size_t(result.risk)]);
        return result.mode==Mode::Once ? message_text(Msg::OnceConsumed,why) : std::wstring(why);
    }
    if (result.limited_restore && result.commit.state==CommitState::Restored)
        return tr(result.commit.error==ClipboardError::None ? Msg::BackupRestored : Msg::BackupWriteFailed);
    if (result.commit.error==ClipboardError::SourceDenied) {
        const auto id=result.read_detail==ReadDetail::SourceUnknown ? Msg::SourceUnknown :
            result.read_detail==ReadDetail::Excluded ? Msg::SourceExcluded :
            result.read_detail==ReadDetail::NotListed ? Msg::SourceNotListed : Msg::Denied;
        return result.mode==Mode::Once ? message_text(Msg::OnceConsumed,tr(id)) : std::wstring(tr(id));
    }
    if (result.mode==Mode::Once && result.commit.state==CommitState::Unchanged &&
        result.commit.error!=ClipboardError::Expired)
        return message_text(Msg::OnceConsumed,result.conversion_error ?
            problem_text(*result.conversion_error) : std::wstring(tr(commit_message(result.commit))));
    if (result.conversion_error) return problem_text(*result.conversion_error);
    if (result.commit.state==CommitState::Published && result.commit.error!=ClipboardError::WpsFailed)
        return conversion_line(result,false);
    if (result.commit.state==CommitState::Published && result.commit.error==ClipboardError::WpsFailed) {
        if (result.wpp_requested && !result.commit.has_wpp &&
            (!result.wps_requested || result.commit.has_wps)) return tr(Msg::WppFailed);
        if (result.commit.has_wpp && !result.commit.has_wps) return tr(Msg::WriterFailed);
    }
    return tr(commit_message(result.commit));
}
} // namespace texhop
