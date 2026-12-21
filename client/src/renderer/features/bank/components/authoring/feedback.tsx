import type { AuthoringIssue } from '../../model/authoring'

export function FieldFeedback({ issues, field }: { issues: AuthoringIssue[]; field: string }) {
  const matching = issues.filter(issue => issue.field === field)
  return matching.length ? <div id={`${field}-error`} className="space-y-1 text-xs text-destructive">{matching.map((issue, i) => <p key={i}>{issue.message}</p>)}</div> : null
}
