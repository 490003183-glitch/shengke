import AppKit
import SwiftUI

/// Management entry point; concrete workflows will be added as they are defined.
final class WorkflowWindowController:NSWindowController {
    init() {
        let panel=NSPanel(contentRect:NSRect(x:0,y:0,width:480,height:300),styleMask:[.titled,.closable,.utilityWindow],backing:.buffered,defer:false)
        panel.title="工作流"
        panel.isReleasedWhenClosed=false
        panel.contentView=NSHostingView(rootView:WorkflowManagerView())
        super.init(window:panel)
        panel.center()
    }
    required init?(coder:NSCoder) {fatalError("init(coder:) has not been implemented")}
}

private struct WorkflowManagerView:View {
    var body:some View {
        VStack(spacing:14) {
            Image(systemName:"arrow.triangle.branch")
                .font(.system(size:34,weight:.light))
                .foregroundStyle(.secondary)
            Text("暂无工作流").font(.title3.weight(.semibold))
            Text("添加工作流后，可在这里管理，\n也可以从“工作流”菜单一键运行。")
                .font(.body).foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
        }
        .padding(32)
        .frame(maxWidth:.infinity,maxHeight:.infinity)
    }
}
