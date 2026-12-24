// Delete and restore through the trash, and its purge.
#include "internal.hpp"
#include "tinto/app/app.hpp"
#include "tinto/job_trash.hpp"
#include "tinto/timestamp.hpp"

namespace tinto::app {

namespace {

tinto::jobs::TrashKind ToKind(DeleteTarget target) {
  switch (target) {
    case DeleteTarget::kJob: return tinto::jobs::TrashKind::kJob;
    case DeleteTarget::kTranscript: return tinto::jobs::TrashKind::kTranscript;
    case DeleteTarget::kAudio: return tinto::jobs::TrashKind::kAudio;
  }
  return tinto::jobs::TrashKind::kJob;
}

DeleteTarget ToTarget(tinto::jobs::TrashKind kind) {
  switch (kind) {
    case tinto::jobs::TrashKind::kJob: return DeleteTarget::kJob;
    case tinto::jobs::TrashKind::kTranscript: return DeleteTarget::kTranscript;
    case tinto::jobs::TrashKind::kAudio: return DeleteTarget::kAudio;
  }
  return DeleteTarget::kJob;
}

TrashResult ResultOf(const std::string& command, const std::string& job_id,
                     const tinto::jobs::TrashResult& done) {
  TrashResult result;
  result.target = ToTarget(done.kind);
  if (!done.ok()) {
    result.outcome = Failure(command + ": " + done.error);
    return result;
  }
  result.job_id = job_id;
  result.trash_id = done.entry;
  return result;
}

}  // namespace

TrashResult App::Delete(const DeleteRequest& request) {
  // The ID names a directory: an invalid one is never joined to a path.
  if (!internal::ValidId(request.job_id)) {
    TrashResult result;
    result.outcome = Failure("delete: job " + request.job_id + " not found");
    return result;
  }
  return ResultOf("delete", request.job_id,
                  tinto::jobs::MoveToTrash(request.job_id, ToKind(request.target)));
}

TrashResult App::Restore(const RestoreRequest& request) {
  if (!internal::ValidId(request.job_id)) {
    TrashResult result;
    result.outcome = Failure("restore: job " + request.job_id + " not found");
    return result;
  }
  std::optional<tinto::jobs::TrashKind> kind;
  if (request.target) kind = ToKind(*request.target);
  return ResultOf("restore", request.job_id,
                  tinto::jobs::RestoreFromTrash(request.job_id, kind));
}

std::vector<std::string> App::PurgeTrash() {
  return tinto::jobs::PurgeTrash(tinto::time::NowMs());
}

}  // namespace tinto::app
