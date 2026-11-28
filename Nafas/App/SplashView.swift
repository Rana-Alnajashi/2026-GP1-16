
import SwiftUI

struct SplashView: View {

    @State private var isActive = false
    @State private var opacity = 0.0
    @State private var scale: CGFloat = 0.8

    var body: some View {
        ZStack {
            if isActive {
                RootView()
            } else {
                ZStack {
                    Color.nafasBackground
                        .ignoresSafeArea()

                    VStack(spacing: 24) {

                        Circle()
                            .fill(Color.white)
                            .frame(width: 120, height: 120)
                            .shadow(
                                color: Color.nafasPrimary.opacity(0.12),
                                radius: 15
                            )
                            .overlay {
                                Image("NafasLogo")
                                    .resizable()
                                    .scaledToFit()
                                    .frame(width: 76, height: 76)
                            }
                            .scaleEffect(scale)

                        Text("app_name")
                            .font(.system(size: 42, weight: .black))
                            .foregroundStyle(Color.nafasPrimary)
                    }
                    .opacity(opacity)
                }
                .onAppear {
                    withAnimation(.easeOut(duration: 1.2)) {
                        self.opacity = 1.0
                        self.scale = 1.0
                    }

                    DispatchQueue.main.asyncAfter(deadline: .now() + 3.0) {
                        withAnimation(.easeInOut(duration: 0.4)) {
                            self.isActive = true
                        }
                    }
                }
            }
        }
    }
}

#Preview {
    SplashView()
}
